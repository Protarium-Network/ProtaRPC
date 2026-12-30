#include "homebrew.h"
#include "utils/logger.h"

#include <coreinit/filesystem_fsa.h>
#include <coreinit/title.h>
#include <malloc.h>
#include <mocha/mocha.h>
#include <nn/acp/client.h>
#include <nn/acp/title.h>
#include <rpxloader/rpxloader.h>
#include <sysapp/title.h>
#include <wuhb_utils/utils.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace {
    constexpr const char *MOUNT_NAME  = "protarpc";
    constexpr uint32_t MAX_ICON_BYTES = 70000;

    bool sRpxLoaderReady = false;
    bool sWuhbUtilsReady = false;
    bool sMochaReady     = false;

    std::string clean(const std::string &text) {
        std::string result;
        for (const char c : text) {
            const bool blank = static_cast<unsigned char>(c) <= ' ';
            if (!blank) {
                result += c;
            } else if (!result.empty() && result.back() != ' ') {
                result += ' ';
            }
        }
        if (!result.empty() && result.back() == ' ') {
            result.pop_back();
        }
        return result;
    }

    template<size_t N>
    void store(char (&target)[N], const std::string &text) {
        snprintf(target, N, "%s", text.c_str());
    }

    // 3Dii U makes Wii U versions of 3DS games. These are the authors it fills in.
    void storeAuthor(HomebrewInfo &info, const std::string &author) {
        const bool is3ds = author == "Nintendo (recompiled)" || author == "3Dii U";
        store(info.author, is3ds ? "Nintendo 3DS" : author);
    }

    bool endsWith(const std::string &text, const char *ending) {
        const size_t length = strlen(ending);
        return text.size() >= length && strcasecmp(text.c_str() + text.size() - length, ending) == 0;
    }

    // Opens a .wuhb for as long as this object exists.
    class Bundle {
    public:
        explicit Bundle(const char *path) {
            if (!sWuhbUtilsReady) {
                return;
            }
            // A previous app may have been closed while its bundle was still open.
            int32_t result = -1;
            WUHBUtils_UnmountBundle(MOUNT_NAME, &result);

            const std::string fullPath = std::string("/vol/external01/") + path;
            result                     = -1;
            mMounted = WUHBUtils_MountBundle(MOUNT_NAME, fullPath.c_str(), BundleSource_FileDescriptor_CafeOS, &result) == WUHB_UTILS_RESULT_SUCCESS &&
                       result >= 0;
        }

        ~Bundle() {
            if (mMounted) {
                int32_t result = -1;
                WUHBUtils_UnmountBundle(MOUNT_NAME, &result);
            }
        }

        Bundle(const Bundle &)            = delete;
        Bundle &operator=(const Bundle &) = delete;

        bool read(const char *file, uint32_t maxSize, std::string &out) const {
            if (!mMounted) {
                return false;
            }
            const std::string path = std::string(MOUNT_NAME) + ":/meta/" + file;
            uint8_t *data          = nullptr;
            uint32_t size          = 0;
            if (WUHBUtils_ReadWholeFile(path.c_str(), &data, &size) != WUHB_UTILS_RESULT_SUCCESS || data == nullptr) {
                return false;
            }
            const bool ok = size > 0 && size <= maxSize;
            if (ok) {
                out.assign(reinterpret_cast<char *>(data), size);
            }
            free(data);
            return ok;
        }

    private:
        bool mMounted = false;
    };

    // A file of an installed title. Games may not read those folders themselves, so Mocha unlocks the client.
    class TitleFile {
    public:
        TitleFile(uint64_t titleId, const char *file) {
            if (!sMochaReady) {
                return;
            }
            FSAInit();
            mClient = FSAAddClient(nullptr);
            // Only open for a moment: what Mocha opens belongs to one app, and is not valid in the next.
            const bool unlocked = mClient > 0 && Mocha_InitLibrary() == MOCHA_RESULT_SUCCESS && Mocha_UnlockFSClientEx(mClient) == MOCHA_RESULT_SUCCESS;
            Mocha_DeInitLibrary();
            if (!unlocked) {
                return;
            }
            for (const char *storage : {"storage_usb01", "storage_mlc01"}) {
                char path[128];
                snprintf(path, sizeof(path), "/vol/%s/usr/title/%08x/%08x/%s", storage,
                         static_cast<unsigned>(titleId >> 32), static_cast<unsigned>(titleId & 0xFFFFFFFF), file);
                if (FSAOpenFileEx(mClient, path, "r", static_cast<FSMode>(0), FS_OPEN_FLAG_NONE, 0, &mFile) == FS_ERROR_OK) {
                    mOpen = true;
                    return;
                }
            }
        }

        ~TitleFile() {
            if (mOpen) {
                FSACloseFile(mClient, mFile);
            }
            if (mClient > 0) {
                FSADelClient(mClient);
            }
        }

        TitleFile(const TitleFile &)            = delete;
        TitleFile &operator=(const TitleFile &) = delete;

        bool exists() const {
            return mOpen;
        }

        bool read(uint32_t maxSize, std::string &out) const {
            // One byte more than allowed, to notice a file that is too large.
            auto *buffer = mOpen ? static_cast<char *>(memalign(0x40, maxSize + 1)) : nullptr;
            if (buffer == nullptr) {
                return false;
            }
            const int32_t size = FSAReadFile(mClient, buffer, 1, maxSize + 1, mFile, 0);
            const bool ok      = size > 0 && static_cast<uint32_t>(size) <= maxSize;
            if (ok) {
                out.assign(buffer, size);
            }
            free(buffer);
            return ok;
        }

    private:
        FSAClientHandle mClient = 0;
        FSAFileHandle mFile     = 0;
        bool mOpen              = false;
    };

    void parseMeta(const std::string &ini, HomebrewInfo &info) {
        std::string longName, shortName, author, section;

        size_t start = 0;
        while (start < ini.size()) {
            size_t end = ini.find('\n', start);
            if (end == std::string::npos) {
                end = ini.size();
            }
            const std::string line = clean(ini.substr(start, end - start));
            start                  = end + 1;

            if (line.empty() || line[0] == ';' || line[0] == '#') {
                continue;
            }
            if (line[0] == '[') {
                section = line.substr(1, line.find(']') - 1);
                continue;
            }
            const size_t equals = line.find('=');
            if (section != "menu" || equals == std::string::npos) {
                continue;
            }
            const std::string key   = clean(line.substr(0, equals));
            const std::string value = clean(line.substr(equals + 1));
            if (key == "longname") {
                longName = value;
            } else if (key == "shortname") {
                shortName = value;
            } else if (key == "author") {
                author = value;
            }
        }

        if (!longName.empty() || !shortName.empty()) {
            store(info.name, longName.empty() ? shortName : longName);
        }
        storeAuthor(info, author);
    }
} // namespace

void initHomebrew() {
    sRpxLoaderReady = RPXLoader_InitLibrary() == RPX_LOADER_RESULT_SUCCESS;
    sWuhbUtilsReady = WUHBUtils_InitLibrary() == WUHB_UTILS_RESULT_SUCCESS;
    sMochaReady     = Mocha_InitLibrary() == MOCHA_RESULT_SUCCESS;
    Mocha_DeInitLibrary();
    if (!sRpxLoaderReady || !sWuhbUtilsReady || !sMochaReady) {
        DEBUG_FUNCTION_LINE_ERR("Homebrew detection is limited: RPXLoader %d, WUHBUtils %d, Mocha %d", sRpxLoaderReady, sWuhbUtilsReady, sMochaReady);
    }
}

void deinitHomebrew() {
    sMochaReady = false;
    if (sWuhbUtilsReady) {
        WUHBUtils_DeInitLibrary();
        sWuhbUtilsReady = false;
    }
    if (sRpxLoaderReady) {
        RPXLoader_DeInitLibrary();
        sRpxLoaderReady = false;
    }
}

bool getHomebrewFromSD(HomebrewInfo &info) {
    // Aroma runs homebrew inside Health & Safety. In any other title the path can
    // belong to homebrew that is about to start, not to what is running now.
    if (!sRpxLoaderReady || OSGetTitleID() != _SYSGetSystemApplicationTitleId(SYSTEM_APP_ID_HEALTH_AND_SAFETY)) {
        return false;
    }

    // The module does not terminate a path that fills the whole buffer.
    char buffer[0x280] = {};
    if (RPXLoader_GetPathOfRunningExecutable(buffer, sizeof(buffer) - 1) != RPX_LOADER_RESULT_SUCCESS) {
        return false;
    }
    std::string path = buffer;
    path.erase(0, path.find_first_not_of('/'));
    if (path.empty()) {
        return false;
    }

    info = {};

    // The file name, in case there is no meta.ini to read.
    std::string name  = path.substr(path.find_last_of('/') + 1);
    const size_t dot  = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) {
        name.resize(dot);
    }
    store(info.name, clean(name));

    if (endsWith(path, ".wuhb")) {
        store(info.bundle, path);
        std::string meta;
        if (Bundle(path.c_str()).read("meta.ini", 0x4000, meta)) {
            parseMeta(meta, info);
        }
    }
    return info.name[0] != '\0';
}

bool getInstalledTitle(uint64_t titleId, HomebrewInfo &info) {
    auto *meta = static_cast<ACPMetaXml *>(memalign(0x40, sizeof(ACPMetaXml)));
    if (meta == nullptr) {
        return false;
    }
    memset(meta, 0, sizeof(*meta));

    bool found = false;
    ACPInitialize();
    if (ACPGetTitleMetaXml(titleId, meta) == ACP_RESULT_SUCCESS) {
        meta->longname_en[sizeof(meta->longname_en) - 1]   = '\0';
        meta->shortname_en[sizeof(meta->shortname_en) - 1] = '\0';
        meta->publisher_en[sizeof(meta->publisher_en) - 1] = '\0';

        std::string name = clean(meta->longname_en);
        if (name.empty()) {
            name = clean(meta->shortname_en);
        }
        if (!name.empty()) {
            info = {};
            store(info.name, name);
            storeAuthor(info, clean(meta->publisher_en));
            info.installedTitle = titleId;
            found = true;
        }
    }
    ACPFinalize();
    free(meta);
    return found;
}

bool readIcon(const HomebrewInfo &info, std::string &icon) {
    if (info.installedTitle != 0) {
        return TitleFile(info.installedTitle, "meta/iconTex.tga").read(MAX_ICON_BYTES, icon);
    }
    return info.bundle[0] != '\0' && Bundle(info.bundle).read("iconTex.tga", MAX_ICON_BYTES, icon);
}

bool isWiiTitle(uint64_t titleId) {
    // The Wii firmware these titles start. GameCube games are packed the same way.
    return TitleFile(titleId, "code/fw.img").exists();
}
