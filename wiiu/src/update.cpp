#include "update.h"
#include "update_file.h"
#include "utils/logger.h"

#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <curl/curl.h>
#include <mocha/mocha.h>
#include <notifications/notifications.h>

#include <atomic>
#include <mutex>

namespace {
    // Empty in a plugin for another server: the official one would replace it.
    constexpr const char *REPOSITORY = PROTARPC_UPDATE_REPO;

    std::string sCurrentVersion;
    std::string sPluginFolder;

    std::atomic<bool> sBusy{false};
    std::atomic<bool> sSwapping{false};
    std::atomic<bool> sDone{false};
    std::atomic<bool> sInstalled{false};

    std::mutex sStatusMutex;
    std::string sStatus = "Not checked yet";

    // What still has to be shown.
    std::string sNotice;
    bool sNoticeIsError = false;

    void setNotice(const std::string &text, bool isError) {
        std::lock_guard<std::mutex> lock(sStatusMutex);
        sNotice        = text;
        sNoticeIsError = isError;
    }

    void setStatus(const std::string &status) {
        std::lock_guard<std::mutex> lock(sStatusMutex);
        sStatus = status;
    }

    struct Download {
        std::string data;
        size_t limit;
    };

    size_t append(char *data, size_t size, size_t count, void *userdata) {
        auto *download = static_cast<Download *>(userdata);
        if (download->data.size() + size * count > download->limit) {
            return 0;
        }
        download->data.append(data, size * count);
        return size * count;
    }

    /** What went wrong, as a number for in the menu: an error of curl, or the status of the server. **/
    long httpGet(const std::string &url, size_t limit, long timeoutSeconds, std::string &out) {
        // This also sets the certificates, so the address is checked.
        CURL *curl = curl_easy_init();
        if (!curl) {
            return -1;
        }
        Download download = {.data = "", .limit = limit};
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        // GitHub refuses requests without a name.
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "ProtaRPC");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &download);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSeconds);

        long status           = 0;
        const CURLcode result = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        curl_easy_cleanup(curl);

        if (result != CURLE_OK || status != 200) {
            DEBUG_FUNCTION_LINE_ERR("%s failed: curl %d, status %ld", url.c_str(), static_cast<int>(result), status);
            return result != CURLE_OK ? static_cast<long>(result) : status;
        }
        out = std::move(download.data);
        return 0;
    }

    /** The text for the menu. **/
    std::string update(bool &failed) {
        failed = true;

        std::string json;
        const std::string latest = std::string("https://api.github.com/repos/") + REPOSITORY + "/releases/latest";
        if (const long error = httpGet(latest, 256 * 1024, 20L, json)) {
            return "Could not reach GitHub (" + std::to_string(error) + ")";
        }
        Release release;
        if (!parseRelease(json, release)) {
            return "The latest release cannot be installed";
        }
        if (!isNewerVersion(release.version, sCurrentVersion)) {
            failed = false;
            return "Up to date";
        }

        const std::string path = findPluginFile(sPluginFolder);
        if (path.empty()) {
            return release.version + " is out, but the plugin was not found";
        }

        setStatus("Downloading " + release.version);
        std::string data;
        const std::string url = std::string("https://github.com/") + REPOSITORY + "/releases/download/" + release.version + "/" + UPDATE_FILE_NAME;
        if (const long error = httpGet(url, release.size, 120L, data)) {
            return "Downloading " + release.version + " failed (" + std::to_string(error) + ")";
        }
        if (!isReleaseFile(data, release)) {
            return "The download of " + release.version + " was damaged";
        }
        if (!writeNewFile(path, data)) {
            return "Could not write to the SD card";
        }

        sSwapping          = true;
        const bool swapped = swapInNewFile(path);
        sSwapping          = false;
        if (!swapped) {
            return "Could not replace the plugin";
        }

        failed     = false;
        sInstalled = true;
        return release.version + " installed, restart the console";
    }
} // namespace

void initUpdate(const char *currentVersion) {
    sCurrentVersion = currentVersion;

    char environment[0x100] = {};
    if (Mocha_InitLibrary() == MOCHA_RESULT_SUCCESS) {
        if (Mocha_GetEnvironmentPath(environment, sizeof(environment)) == MOCHA_RESULT_SUCCESS) {
            environment[sizeof(environment) - 1] = '\0';
            sPluginFolder                        = std::string(environment) + "/plugins";
        }
        Mocha_DeInitLibrary();
    }
}

bool hasUpdates() {
    return REPOSITORY[0] != '\0';
}

void resetUpdate() {
    if (sBusy.exchange(false)) {
        setStatus("Not checked yet");
    }
    sSwapping = false;
}

void runUpdate(bool askedByUser) {
    // A second time would only download the same version again.
    if (!hasUpdates() || sInstalled || sBusy.exchange(true)) {
        return;
    }
    setStatus("Checking...");

    bool failed;
    const std::string result = update(failed);
    setStatus(result);
    sDone = !failed;
    sBusy = false;

    if (sInstalled) {
        setNotice("ProtaRPC " + result, false);
    } else if (askedByUser && failed) {
        setNotice("ProtaRPC: " + result, true);
    } else if (askedByUser) {
        setNotice("ProtaRPC is up to date", false);
    }
}

bool needsUpdateCheck() {
    return hasUpdates() && !sDone && !sBusy;
}

void waitForUpdateSwap() {
    for (int i = 0; i < 150 && sSwapping; i++) {
        OSSleepTicks(OSMillisecondsToTicks(20));
    }
}

void showUpdateNotice() {
    // Not longer locked than needed: an app can end at any moment, and its threads with it.
    std::string text;
    bool isError;
    {
        std::lock_guard<std::mutex> lock(sStatusMutex);
        text    = sNotice;
        isError = sNoticeIsError;
    }
    if (text.empty()) {
        return;
    }
    // The standard 2 seconds are too short for something that nobody waits for.
    constexpr float SECONDS = 12.0f;
    constexpr NMColor WHITE = {255, 255, 255, 255}, GREY = {100, 100, 100, 255}, RED = {237, 28, 36, 255};

    const auto result = isError ? NotificationModule_AddErrorNotificationEx(text.c_str(), SECONDS, 0.5f, WHITE, RED, nullptr, nullptr, true)
                                       : NotificationModule_AddInfoNotificationEx(text.c_str(), SECONDS, WHITE, GREY, nullptr, nullptr, true);
    if (result == NOTIFICATION_MODULE_RESULT_SUCCESS) {
        setNotice("", false);
    }
}

std::string updateStatus() {
    std::lock_guard<std::mutex> lock(sStatusMutex);
    return sStatus;
}
