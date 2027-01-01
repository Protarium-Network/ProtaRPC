#include "notifications/notification_defines.h"
#include "homebrew.h"
#include "update.h"
#include "utils/logger.h"
#include "wii_alive.h"
#include <coreinit/filesystem.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/thread.h>
#include <coreinit/title.h>
#include <coreinit/time.h>
#include <sysapp/switch.h>
#include <cstdint>
#include <wups.h>
#include <wups/config/WUPSConfigCategory.h>
#include <wups/config/WUPSConfigItemBoolean.h>
#include <notifications/notifications.h>
#include <wups/config_api.h>
#include <curl/curl.h>

#include <cstdio>
#include <cstring>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>


/**
    Mandatory plugin information.
    If not set correctly, the loader will refuse to use the plugin.
**/
// The updater compares this with the tag of the latest release.
#define PLUGIN_VERSION "v1.8.0"

WUPS_PLUGIN_NAME("ProtaRPC");
WUPS_PLUGIN_DESCRIPTION("Shows your Wii U games and homebrew on Discord");
WUPS_PLUGIN_VERSION(PLUGIN_VERSION);
WUPS_PLUGIN_AUTHOR("Protarium Network");
WUPS_PLUGIN_LICENSE("GPLv2");

#define TOKEN_STORAGE_KEY                 "deviceToken"
#define WII_ALIVE_STORAGE_KEY             "wiiAlive"
#define WII_MODE_STORAGE_KEY              "wiiModeAlive"
#define AUTO_UPDATE_STORAGE_KEY           "autoUpdate"

/**
    All of this defines can be used in ANY file.
    It's possible to split it up into multiple files.

**/
WUPS_USE_WUT_DEVOPTAB();                // Use the wut devoptabs
WUPS_USE_STORAGE("protarpc"); // Unique id for the storage api

// Set with `make SERVER_URL=https://...`
constexpr const char *SERVER_URL = PROTARPC_SERVER_URL;
constexpr int PRESENCE_INTERVAL_SECONDS = 30;
constexpr int UPDATE_AFTER_SECONDS      = 15;

bool curlIsReady = false;

// Whether Wii games tell the server that the console is still on: from the Wii U Menu, and in Wii mode.
bool sWiiAlive     = true;
bool sWiiModeAlive = true;

bool sAutoUpdate = true;

std::atomic<bool> sMenuOpen{false};

enum class LinkState : uint32_t {
    Unlinked = 0,
    Linking,
    Linked
};

std::string sDeviceToken;
std::string sLinkCode;
std::mutex sLinkMutex;
std::atomic<LinkState> sLinkState{LinkState::Unlinked};

std::atomic<bool> sPresenceLoopRunning{false};
std::atomic<uint32_t> sPresenceLoopGeneration{0};
std::atomic<bool> requestInFlight{false};
std::atomic<bool> linkInProgress{false};

std::string getDeviceToken() {
    std::lock_guard<std::mutex> lock(sLinkMutex);
    return sDeviceToken;
}

void setDeviceToken(const std::string &token) {
    {
        std::lock_guard<std::mutex> lock(sLinkMutex);
        sDeviceToken = token;
    }
    WUPSStorageAPI::Store(TOKEN_STORAGE_KEY, token);
    WUPSStorageAPI::SaveStorage();
}

std::string accountStatusText() {
    switch (sLinkState.load()) {
        case LinkState::Linked:
            return "Linked";
        case LinkState::Linking:
            return "Linking...";
        default:
            return "Not linked";
    }
}

std::string linkCodeText() {
    std::lock_guard<std::mutex> lock(sLinkMutex);
    return sLinkCode.empty() ? "-" : sLinkCode;
}

void handleUnauthorized() {
    const LinkState previous = sLinkState.exchange(LinkState::Unlinked);
    if (previous == LinkState::Linked) {
        setDeviceToken("");
        NotificationModule_AddErrorNotification("This console was unlinked from your account");
    }
}

void unlinkAccount() {
    if (sLinkState.load() != LinkState::Linked) {
        return;
    }
    sLinkState = LinkState::Unlinked;
    setDeviceToken("");
    {
        std::lock_guard<std::mutex> lock(sLinkMutex);
        sLinkCode.clear();
    }
    NotificationModule_AddInfoNotification("Unlinked from account");
}

// http stuff
size_t writeToString(char *data, size_t size, size_t count, void *userdata) {
    static_cast<std::string *>(userdata)->append(data, size * count);
    return size * count;
}

std::string trim(const std::string &text) {
    size_t start = text.find_first_not_of(" \r\n\t");
    size_t end = text.find_last_not_of(" \r\n\t");
    return start == std::string::npos ? "" : text.substr(start, end - start + 1);
}

// func to send a post request
long httpPost(const std::string &url, const std::string &body, std::string &response,
              const std::string &token = "", long timeoutSeconds = 10L,
              const char *contentType = "text/plain", bool wiiMode = false) {
    CURL *curl = curl_easy_init();
    if (!curl) {
        return -1;
    }

    struct curl_slist *headers = nullptr;
    const std::string type = std::string("Content-Type: ") + contentType;
    headers = curl_slist_append(headers, type.c_str());
    const std::string origin = std::string("Origin: ") + SERVER_URL;
    headers = curl_slist_append(headers, origin.c_str());
    if (wiiMode) {
        // The last sign of life until the console is back from Wii mode, so the server has to keep the status.
        headers = curl_slist_append(headers, "X-ProtaRPC-Mode: wii");
    }
    if (!token.empty()) {
        // With this the server hears from Wii games themselves, and notices when the console is turned off.
        // Sent every time, as nothing announces that Wii mode is about to start.
        const std::string aliveId = wiiAliveId();
        if (!aliveId.empty()) {
            headers = curl_slist_append(headers, ("X-ProtaRPC-Alive: " + aliveId).c_str());
        }
        std::string auth = "Authorization: Bearer " + token;
        headers = curl_slist_append(headers, auth.c_str());
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    // The size has to be given: an icon contains zero bytes.
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.data());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSeconds);

    long status = -1;
    if (curl_easy_perform(curl) == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return status;
}

// What is known about the running app. Only the presence request uses this, and there is one at a time.
struct RunningApp {
    bool checked      = false;
    bool isHomebrew   = false;
    bool isWii        = false;
    int iconAttempts  = 0;
    char iconHash[65] = {};
    HomebrewInfo info;
};
RunningApp sApp;

/**
    The system apps at the bottom of the Wii U Menu and the HOME Menu run in a process of their own, on top of the
    Wii U Menu or a game. That one goes on in the background, and tells the server what is in front of it.
**/
// Notifications are a part of the HOME Menu instead of a process, so this is only a number of our own.
constexpr uint32_t NOTIFICATIONS = 100;

std::atomic<uint32_t> sFrontProcess{0};
std::atomic<uint32_t> sFrontSince{0}; // in seconds
std::atomic<bool> sInBackground{false};

uint32_t nowInSeconds() {
    return static_cast<uint32_t>(OSTicksToSeconds(OSGetTime()));
}

uint64_t frontTitle() {
    if (!sInBackground) {
        return 0;
    }
    // The region does not matter to the server, this is the American one.
    switch (sFrontProcess.load()) {
        case SYSAPP_PFID_BROWSER:
            return 0x000500301001210A;
        case SYSAPP_PFID_ESHOP:
            return 0x000500301001410A;
        case SYSAPP_PFID_FRIENDLIST:
            return 0x000500301001510A;
        case SYSAPP_PFID_MIIVERSE:
            return 0x000500301001610A;
        case SYSAPP_PFID_DOWNLOAD_MANAGEMENT:
            return 0x000500301001810A;
        case NOTIFICATIONS:
            return 0x000500101004D100;
        default:
            return 0;
    }
}

/**
    In the background only core 2 goes on: a thread that is anywhere else stands still until the app is back.
    A std::thread may run on every core and cannot be moved afterwards, so this one starts there.
**/
bool startOnBackgroundCore(OSThreadEntryPointFn entry, int argument) {
    constexpr uint32_t STACK_SIZE = 128 * 1024;

    auto *thread = static_cast<OSThread *>(MEMAllocFromDefaultHeapEx(sizeof(OSThread) + STACK_SIZE, 16));
    if (!thread) {
        return false;
    }
    memset(thread, 0, sizeof(*thread));

    if (!OSCreateThread(thread, entry, argument, nullptr, reinterpret_cast<uint8_t *>(thread) + sizeof(OSThread) + STACK_SIZE,
                        STACK_SIZE, 16, OS_THREAD_ATTRIB_AFFINITY_CPU2 | OS_THREAD_ATTRIB_DETACHED)) {
        MEMFreeToDefaultHeap(thread);
        return false;
    }
    OSSetThreadDeallocator(thread, [](OSThread *ended, void *) { MEMFreeToDefaultHeap(ended); });
    // The same as for a std::thread: a game on this core gets its turn every millisecond.
    OSSetThreadRunQuantum(thread, 1000);
    OSResumeThread(thread);
    return true;
}

constexpr int MAX_ICON_ATTEMPTS = 3;

void uploadIcon(const std::string &token) {
    if (sApp.iconHash[0] != '\0' || sApp.iconAttempts >= MAX_ICON_ATTEMPTS) {
        return;
    }
    sApp.iconAttempts++;

    std::string icon, response;
    if (!readIcon(sApp.info, icon)) {
        return;
    }
    const long status      = httpPost(std::string(SERVER_URL) + "/api/homebrew/icon", icon, response, token, 10L, "application/octet-stream");
    const std::string hash = trim(response);
    if (status == 200 && hash.size() == sizeof(sApp.iconHash) - 1) {
        snprintf(sApp.iconHash, sizeof(sApp.iconHash), "%s", hash.c_str());
    } else {
        DEBUG_FUNCTION_LINE_ERR("Uploading the icon failed, status %ld", status);
    }
}

long postHomebrew(const std::string &token) {
    std::string response;
    const std::string body = std::string(sApp.info.name) + "\n" + sApp.info.author + "\n" + sApp.iconHash;
    const long status      = httpPost(std::string(SERVER_URL) + "/api/homebrew/presence", body, response, token, 10L, "text/plain", sApp.isWii);
    if (status == 200 && trim(response) == "icon") {
        // The server lost the icon, upload it again next time.
        sApp.iconHash[0] = '\0';
    }
    return status;
}

long sendHomebrew(const std::string &token) {
    if (sApp.isWii && sApp.iconHash[0] == '\0') {
        // The console can restart in Wii mode any moment, so the name goes first.
        postHomebrew(token);
    }
    uploadIcon(token);
    return postHomebrew(token);
}

// Also from ON_RELEASE_FOREGROUND, which cannot wait long.
long sendFrontTitle(const std::string &token, uint64_t titleId, long timeoutSeconds) {
    char titleIdHex[17];
    snprintf(titleIdHex, sizeof(titleIdHex), "%016llx", static_cast<unsigned long long>(titleId));

    std::string response;
    return httpPost(std::string(SERVER_URL) + "/api/updatePresence", titleIdHex, response, token, timeoutSeconds);
}

long sendTitle(const std::string &token, uint64_t titleId) {
    char titleIdHex[17];
    snprintf(titleIdHex, sizeof(titleIdHex), "%016llx", static_cast<unsigned long long>(titleId));

    std::string response;
    const long status = httpPost(std::string(SERVER_URL) + "/api/updatePresence", titleIdHex, response, token, 10L, "text/plain", sApp.isWii);
    if (status == 200 && trim(response) == "unknown" && getInstalledTitle(titleId, sApp.info)) {
        sApp.isHomebrew = true;
        return sendHomebrew(token);
    }
    return status;
}

// send presence updates
void sendPresence(std::string token) {
    if (!sApp.checked) {
        sApp.isWii      = isWiiTitle(OSGetTitleID());
        sApp.isHomebrew = getHomebrewFromSD(sApp.info);
        sApp.checked    = true;
    }

    const uint64_t front = sApp.isWii ? 0 : frontTitle();
    const long status    = front != 0 ? sendFrontTitle(token, front, 25L) : sApp.isHomebrew ? sendHomebrew(token) : sendTitle(token, OSGetTitleID());
    DEBUG_FUNCTION_LINE_INFO("Presence update finished, status %ld", status);
    if (status == 401) {
        handleUnauthorized();
    }
    requestInFlight = false;
}

/** False if an earlier one is still busy. **/
bool sendPresenceNow() {
    if (!curlIsReady) {
        return true;
    }

    std::string token = getDeviceToken();
    if (token.empty()) {
        return true;
    }
    if (requestInFlight.exchange(true)) {
        return false;
    }

    const auto send = [](int, void *) {
        sendPresence(getDeviceToken());
        return 0;
    };
    if (!sInBackground || !startOnBackgroundCore(send, 0)) {
        std::thread(sendPresence, token).detach();
    }
    return true;
}

void startUpdate(bool askedByUser) {
    const auto update = [](int asked, void *) {
        runUpdate(asked != 0);
        return 0;
    };
    // On this core it also goes on when the HOME Menu opens.
    if (curlIsReady) {
        startOnBackgroundCore(update, askedByUser);
    }
}

bool isWiiUMenu() {
    // The fourth digit from the end is the region.
    return (OSGetTitleID() & ~0xF00ull) == 0x0005001010040000;
}

void presenceLoop(uint32_t generation) {
    int menuSeconds = 0;
    int elapsed    = PRESENCE_INTERVAL_SECONDS;
    uint64_t front = frontTitle();

    while (sPresenceLoopRunning.load() && sPresenceLoopGeneration.load() == generation) {
        OSSleepTicks(OSSecondsToTicks(1));

        if (sPresenceLoopGeneration.load() != generation) {
            break;
        }

#ifdef ALIVE_LOG
        // Not right at the start: the Wii U Menu is still loading then.
        static int testSeconds = 0;
        if (testSeconds < 12 && ++testSeconds == 12) {
            showWiiAliveTest();
        }
#endif

        // Only in the Wii U Menu, so that no game has to share the network and the SD card.
        if (sAutoUpdate && !sInBackground && menuSeconds < UPDATE_AFTER_SECONDS && isWiiUMenu() &&
            ++menuSeconds == UPDATE_AFTER_SECONDS && needsUpdateCheck()) {
            startUpdate(false);
        }

        if (!sInBackground && !sMenuOpen) {
            showUpdateNotice();
        }

        // From the HOME Menu another app can open while this one stays in the background.
        if (const uint64_t now = frontTitle(); now != front) {
            front   = now;
            elapsed = PRESENCE_INTERVAL_SECONDS;
            if (front != 0) {
                // One that was busy when the app went to the background may stand still.
                requestInFlight = false;
            }
        }

        if (++elapsed >= PRESENCE_INTERVAL_SECONDS) {
            elapsed = 0;
            // With only the HOME Menu on top there is nothing to show.
            if ((!sInBackground || front != 0) && !sendPresenceNow()) {
                // It may be about what was there before, so not in half a minute but in a second.
                elapsed = PRESENCE_INTERVAL_SECONDS;
            }
        }
    }
}

void startPresenceLoop() {
    const uint32_t generation = sPresenceLoopGeneration.load() + 1;
    sPresenceLoopGeneration = generation;
    sPresenceLoopRunning = true;

    DEBUG_FUNCTION_LINE_INFO("Presence loop started (generation %u)", generation);
    const auto loop = [](int argument, void *) {
        presenceLoop(static_cast<uint32_t>(argument));
        return 0;
    };
    if (!startOnBackgroundCore(loop, static_cast<int>(generation))) {
        std::thread(presenceLoop, generation).detach();
    }
}

// end presence
void endPresence(std::string token) {
    // A Wii game does not end here, the console only restarts in Wii mode.
    if (token.empty() || sApp.isWii) {
        return;
    }

    std::string response;
    long status = httpPost(std::string(SERVER_URL) + "/api/clearPresence", "", response, token, 2L);
    DEBUG_FUNCTION_LINE_INFO("Presence clear done, status %ld", status);
    if (status == 401) {
        handleUnauthorized();
    }
}

// the account linking process
// itll get a linking code then poll /link/status for 10mins until its linked
void runLinking() {
    std::string response;
    long status = httpPost(std::string(SERVER_URL) + "/api/link/start?type=symbols", "", response);

    size_t newline = response.find('\n');
    if (status != 200 || newline == std::string::npos) {
        NotificationModule_AddErrorNotification("Linking failed: could not reach server");
        sLinkState = LinkState::Unlinked;
        linkInProgress = false;
        return;
    }

    std::string code = trim(response.substr(0, newline));
    std::string secret = trim(response.substr(newline + 1));

    {
        std::lock_guard<std::mutex> lock(sLinkMutex);
        sLinkCode = code;
    }

    for (int attempt = 0; attempt < 200; attempt++) {
        OSSleepTicks(OSSecondsToTicks(3));

        std::string pollResponse;
        status = httpPost(std::string(SERVER_URL) + "/api/link/status", secret, pollResponse);

        if (status == 200) {
            setDeviceToken(trim(pollResponse));
            {
                std::lock_guard<std::mutex> lock(sLinkMutex);
                sLinkCode.clear();
            }
            sLinkState = LinkState::Linked;
            NotificationModule_AddInfoNotification("Linked successfully!");
            linkInProgress = false;
            return;
        }
        if (status == 404 || status == 410) {
            break;
        }
    }

    {
        std::lock_guard<std::mutex> lock(sLinkMutex);
        sLinkCode.clear();
    }
    sLinkState = LinkState::Unlinked;
    linkInProgress = false;
    NotificationModule_AddErrorNotification("Link code expired, try again");
}

void startLinking() {
    if (!curlIsReady || sLinkState.load() != LinkState::Unlinked || linkInProgress.exchange(true)) {
        return;
    }
    sLinkState = LinkState::Linking;
    std::thread(runLinking).detach();
}

int32_t accountValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", accountStatusText().c_str());
    return 0;
}

int32_t accountValueSelectedDisplay(void *, char *out, int32_t outSize) {
    const char *text;
    switch (sLinkState.load()) {
        case LinkState::Linked:
            text = "Linked";
            break;
        case LinkState::Linking:
            text = "Linking...";
            break;
        default:
            text = "Press A to link";
            break;
    }
    snprintf(out, static_cast<size_t>(outSize), "%s", text);
    return 0;
}

void accountItemInput(void *, WUPSConfigSimplePadData input) {
    if (static_cast<uint32_t>(input.buttons_d) & static_cast<uint32_t>(WUPS_CONFIG_BUTTON_A)) {
        startLinking();
    }
}

int32_t linkCodeValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", linkCodeText().c_str());
    return 0;
}

int32_t unlinkValueDisplay(void *, char *out, int32_t outSize) {
    const char *text;
    switch (sLinkState.load()) {
        case LinkState::Linked:
            text = "Press A to unlink";
            break;
        case LinkState::Linking:
            text = "Linking...";
            break;
        default:
            text = "Not linked";
            break;
    }
    snprintf(out, static_cast<size_t>(outSize), "%s", text);
    return 0;
}

void unlinkItemInput(void *, WUPSConfigSimplePadData input) {
    if (static_cast<uint32_t>(input.buttons_d) & static_cast<uint32_t>(WUPS_CONFIG_BUTTON_A)) {
        unlinkAccount();
    }
}

void addCustomItem(WUPSConfigCategoryHandle catHandle, const char *displayName,
                   int32_t (*valueDisplay)(void *, char *, int32_t),
                   int32_t (*selectedDisplay)(void *, char *, int32_t),
                   void (*input)(void *, WUPSConfigSimplePadData)) {
    WUPSConfigAPIItemCallbacksV2 callbacks        = {};
    callbacks.getCurrentValueDisplay              = valueDisplay;
    callbacks.getCurrentValueSelectedDisplay      = selectedDisplay != nullptr ? selectedDisplay : valueDisplay;
    callbacks.onInput                             = input;

    WUPSConfigAPIItemOptionsV2 options = {};
    options.displayName = displayName;
    options.context     = nullptr;
    options.callbacks   = callbacks;

    WUPSConfigItemHandle handle;
    WUPSConfigAPIStatus err = WUPSConfigAPI_Item_Create(options, &handle);
    if (err != WUPSCONFIG_API_RESULT_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("Failed to create config item '%s': %s", displayName, WUPSConfigAPI_GetStatusStr(err));
        return;
    }

    if ((err = WUPSConfigAPI_Category_AddItem(catHandle, handle)) != WUPSCONFIG_API_RESULT_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("Failed to add config item '%s': %s", displayName, WUPSConfigAPI_GetStatusStr(err));
        WUPSConfigAPI_Item_Destroy(handle);
    }
}

int32_t versionValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", PLUGIN_VERSION);
    return 0;
}

int32_t updateValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", updateStatus().c_str());
    return 0;
}

void updateItemInput(void *, WUPSConfigSimplePadData input) {
    if (static_cast<uint32_t>(input.buttons_d) & static_cast<uint32_t>(WUPS_CONFIG_BUTTON_A)) {
        startUpdate(true);
    }
}

void autoUpdateChanged(ConfigItemBoolean *, bool enabled) {
    sAutoUpdate = enabled;
    WUPSStorageAPI::Store(AUTO_UPDATE_STORAGE_KEY, enabled);
}

std::string wiiStatusText(bool wiiMode) {
    if (!(wiiMode ? sWiiModeAlive : sWiiAlive)) {
        return "Off";
    }
    return getDeviceToken().empty() ? "Link this console first" : wiiAliveStatus(wiiMode);
}

int32_t wiiStatusValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", wiiStatusText(false).c_str());
    return 0;
}

int32_t wiiModeStatusValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", wiiStatusText(true).c_str());
    return 0;
}

#ifdef ALIVE_LOG
int32_t wiiLastGameValueDisplay(void *, char *out, int32_t outSize) {
    snprintf(out, static_cast<size_t>(outSize), "%s", wiiAliveLastGame().c_str());
    return 0;
}
#endif

void wiiAliveChanged(ConfigItemBoolean *, bool enabled) {
    // Used from the next start of the console: the running system keeps what it has.
    WUPSStorageAPI::Store(WII_ALIVE_STORAGE_KEY, enabled);
}

void wiiModeAliveChanged(ConfigItemBoolean *, bool enabled) {
    WUPSStorageAPI::Store(WII_MODE_STORAGE_KEY, enabled);
}

WUPSConfigAPICallbackStatus ConfigMenuOpenedCallback(WUPSConfigCategoryHandle rootHandle) {
    sMenuOpen = true;

    // To use the C++ API, we create new WUPSConfigCategory from the root handle!
    WUPSConfigCategory root = WUPSConfigCategory(rootHandle);

    // The functions of the Config API come in two variants: One that throws an exception, and another one which doesn't
    // To use the Config API without exception see the example below this try/catch block.
    try {
        auto accountCat = WUPSConfigCategory::Create("Account");
        addCustomItem(accountCat.getHandle(), "Link this console", accountValueDisplay, accountValueSelectedDisplay, accountItemInput);
        addCustomItem(accountCat.getHandle(), "Link code", linkCodeValueDisplay, nullptr, nullptr);
        addCustomItem(accountCat.getHandle(), "Unlink this console", unlinkValueDisplay, nullptr, unlinkItemInput);
        root.add(std::move(accountCat));

        auto wiiCat = WUPSConfigCategory::Create("Wii games on the Wii U Menu");
        wiiCat.add(WUPSConfigItemBoolean::Create(WII_ALIVE_STORAGE_KEY, "Notice when the console is turned off (restart after changing)", true, sWiiAlive, wiiAliveChanged));
        addCustomItem(wiiCat.getHandle(), "Status", wiiStatusValueDisplay, nullptr, nullptr);
#ifdef ALIVE_LOG
        addCustomItem(wiiCat.getHandle(), "Last Wii game", wiiLastGameValueDisplay, nullptr, nullptr);
#endif
        root.add(std::move(wiiCat));

        auto wiiModeCat = WUPSConfigCategory::Create("Wii mode (homebrew and USB loaders)");
        wiiModeCat.add(WUPSConfigItemBoolean::Create(WII_MODE_STORAGE_KEY, "Show homebrew, notice when turned off (restart after changing)", true, sWiiModeAlive, wiiModeAliveChanged));
        addCustomItem(wiiModeCat.getHandle(), "Status", wiiModeStatusValueDisplay, nullptr, nullptr);
        root.add(std::move(wiiModeCat));

        auto updateCat = WUPSConfigCategory::Create("Updates");
        addCustomItem(updateCat.getHandle(), "Version", versionValueDisplay, nullptr, nullptr);
        if (hasUpdates()) {
            updateCat.add(WUPSConfigItemBoolean::Create(AUTO_UPDATE_STORAGE_KEY, "Install new versions automatically", true, sAutoUpdate, autoUpdateChanged));
            addCustomItem(updateCat.getHandle(), "Check now (press A)", updateValueDisplay, nullptr, updateItemInput);
        }
        root.add(std::move(updateCat));
    } catch (std::exception &e) {
        DEBUG_FUNCTION_LINE_ERR("Creating config menu failed: %s", e.what());
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    return WUPSCONFIG_API_CALLBACK_RESULT_SUCCESS;
}

void ConfigMenuClosedCallback() {
    sMenuOpen = false;
    WUPSStorageAPI::SaveStorage();
}

/**
    Gets called ONCE when the plugin was loaded.
**/
INITIALIZE_PLUGIN() {
    // Logging only works when compiled with `make DEBUG=1`. See the README for more information.
    initLogging();
    DEBUG_FUNCTION_LINE("INITIALIZE_PLUGIN");

    NotificationModule_InitLibrary();
    initHomebrew();
    initUpdate(PLUGIN_VERSION);
    curlIsReady = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;

    WUPSConfigAPIOptionsV1 configOptions = {.name = "ProtaRPC"};
    if (WUPSConfigAPI_Init(configOptions, ConfigMenuOpenedCallback, ConfigMenuClosedCallback) != WUPSCONFIG_API_RESULT_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("Failed to init config api");
    }

    WUPSStorageError storageRes;
    if ((storageRes = WUPSStorageAPI::GetOrStoreDefault(TOKEN_STORAGE_KEY, sDeviceToken, std::string(""))) != WUPS_STORAGE_ERROR_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("GetOrStoreDefault failed: %s (%d)", WUPSStorageAPI_GetStatusStr(storageRes), storageRes);
    }
    if ((storageRes = WUPSStorageAPI::GetOrStoreDefault(WII_ALIVE_STORAGE_KEY, sWiiAlive, true)) != WUPS_STORAGE_ERROR_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("GetOrStoreDefault failed: %s (%d)", WUPSStorageAPI_GetStatusStr(storageRes), storageRes);
    }
    if ((storageRes = WUPSStorageAPI::GetOrStoreDefault(WII_MODE_STORAGE_KEY, sWiiModeAlive, true)) != WUPS_STORAGE_ERROR_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("GetOrStoreDefault failed: %s (%d)", WUPSStorageAPI_GetStatusStr(storageRes), storageRes);
    }
    if ((storageRes = WUPSStorageAPI::GetOrStoreDefault(AUTO_UPDATE_STORAGE_KEY, sAutoUpdate, true)) != WUPS_STORAGE_ERROR_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("GetOrStoreDefault failed: %s (%d)", WUPSStorageAPI_GetStatusStr(storageRes), storageRes);
    }
    if ((storageRes = WUPSStorageAPI::SaveStorage()) != WUPS_STORAGE_ERROR_SUCCESS) {
        DEBUG_FUNCTION_LINE_ERR("SaveStorage failed: %s (%d)", WUPSStorageAPI_GetStatusStr(storageRes), storageRes);
    }

    // A stored token means this console is already linked.
    sLinkState = sDeviceToken.empty() ? LinkState::Unlinked : LinkState::Linked;

    startPresenceLoop();

    deinitLogging();
}

/**
    Gets called when the plugin will be unloaded.
**/
DEINITIALIZE_PLUGIN() {
    DEBUG_FUNCTION_LINE("DEINITIALIZE_PLUGIN");

    sPresenceLoopRunning = false;
    sPresenceLoopGeneration++;
    deinitHomebrew();
}

/**
    Gets called when an application starts.
**/
ON_APPLICATION_START() {
    initLogging();

    // Requests of the previous app ended together with it.
    sApp            = {};
    sFrontProcess   = 0;
    sInBackground   = false;
    requestInFlight = false;
    resetUpdate();
    sMenuOpen = false;

    if ((sWiiAlive || sWiiModeAlive) && !getDeviceToken().empty()) {
        prepareWiiAlive(getDeviceToken(), sWiiAlive, sWiiModeAlive);
    }

    startPresenceLoop();
    sendPresenceNow();

    DEBUG_FUNCTION_LINE("ON_APPLICATION_START");
}

/**
 * Gets called when an application actually ends
 */
ON_APPLICATION_ENDS() {
    endPresence(getDeviceToken());
    waitForUpdateSwap();

    deinitLogging();
}

ON_RELEASE_FOREGROUND() {
    // An older request was refused, or that app is closed again.
    if (nowInSeconds() - sFrontSince > 10) {
        sFrontProcess = 0;
    }
    sInBackground = true;
    const std::string token = getDeviceToken();
    if (const uint64_t front = frontTitle(); front != 0 && !sApp.isWii && !token.empty()) {
        sendFrontTitle(token, front, 2L);
        return;
    }
    DEBUG_FUNCTION_LINE_INFO("ON_RELEASE_FOREGROUND: clearing presence");
    endPresence(getDeviceToken());
}

ON_ACQUIRED_FOREGROUND() {
    sInBackground = false;
    sFrontProcess = 0;
    DEBUG_FUNCTION_LINE_INFO("ON_ACQUIRED_FOREGROUND: restoring presence");
    sendPresenceNow();
}

/**
    Gets called when an application request to exit.
**/
ON_APPLICATION_REQUESTS_EXIT() {
    DEBUG_FUNCTION_LINE_INFO("ON_APPLICATION_REQUESTS_EXIT");

    endPresence(getDeviceToken());
}

/**
    The only way to bring another process to the front. It is also called by the HOME Menu and by the system apps,
    so this may do nothing more than remember which one.
**/
DECL_FUNCTION(int32_t, OSSendAppSwitchRequest, uint32_t process, void *args, uint32_t size, uint32_t a, uint32_t b, uint32_t c) {
    // The HOME Menu is only on top of what was there.
    if (process != SYSAPP_PFID_HOME_MENU) {
        sFrontProcess = process;
        sFrontSince   = nowInSeconds();
    }
    return real_OSSendAppSwitchRequest(process, args, size, a, b, c);
}
WUPS_MUST_REPLACE_FOR_PROCESS(OSSendAppSwitchRequest, WUPS_LOADER_LIBRARY_COREINIT, OSSendAppSwitchRequest, WUPS_FP_TARGET_PROCESS_ALL);

/** The HOME Menu loads another package when it shows the notifications, and its own again afterwards. **/
DECL_FUNCTION(int32_t, FSOpenFileAsync, FSClient *client, FSCmdBlock *block, const char *path, const char *mode, FSFileHandle *handle,
              FSErrorFlag errors, FSAsyncData *async) {
    if (path && strstr(path, "/Package/Inf")) {
        sFrontProcess = NOTIFICATIONS;
    } else if (path && sFrontProcess == NOTIFICATIONS && strstr(path, "/Package/Hbm")) {
        sFrontProcess = 0;
    }
    return real_FSOpenFileAsync(client, block, path, mode, handle, errors, async);
}
WUPS_MUST_REPLACE_FOR_PROCESS(FSOpenFileAsync, WUPS_LOADER_LIBRARY_COREINIT, FSOpenFileAsync, WUPS_FP_TARGET_PROCESS_HOME_MENU);
