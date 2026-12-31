// SPDX-License-Identifier: GPL-2.0-or-later
//
// How the system is made to use a changed boot file comes from ProMote, by yossariano:
// https://github.com/yossariano/fakemote-wiiupro (GPL-2.0-or-later)
// ProMote uses the same file on the RAM disk, so both plugins can be used together.
#include "wii_alive.h"
#include "utils/logger.h"
#include "wii_boot_file.h"
#include <algorithm>
#include <coreinit/filesystem_fsa.h>
#include <coreinit/time.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <malloc.h>
#include <mocha/mocha.h>
#include <mocha/otp.h>
#include <mutex>
#include <vector>

#ifdef ALIVE_LOG
#include <notifications/notifications.h>
#endif

namespace {
    // The only address that takes plain http, which is all a Wii game can use. It passes the sign on.
    constexpr const char *ALIVE_HOST = PROTAG_HOST;

    constexpr const char *SLC_MOUNT  = "/vol/protarpc_slc";
    constexpr const char *RAM_MOUNT  = "/vol/protarpc_ram";
    constexpr const char *STOCK_FILE = "/vol/protarpc_slc/sys/title/00050010/10004001/code/c2w.img";
    constexpr const char *RAM_FILE   = "/vol/protarpc_ram/sys/c2v.img";
    constexpr uint64_t ROOM          = 0x100000;
    constexpr size_t HEADER_SIZE     = 0x200;

    std::mutex sMutex;
    std::string sId;
    bool sReady = false;
    std::string sStatus = "Not started";
    std::vector<uint8_t> sOurHeader; // of the file as we left it, with its SHA-1

    // Words of MCP (system 5.5.x). The entry of the table goes last, when everything it needs is there.
    struct Word {
        uint32_t address, stock, changed;
    };
    constexpr Word SIGNATURE     = {0x0500A818, 0xf04efcca, 0x20002000};
    constexpr Word REDIRECTION[] = {
            // A log line becomes "/vol/system_ram/c2v.img".
            {0x05062110, 0x4d43502d, 0x2f766f6c},
            {0x05062114, 0x434d5054, 0x2f737973},
            {0x05062118, 0x3a204275, 0x74656d5f},
            {0x0506211C, 0x66666572, 0x72616d2f},
            {0x05062120, 0x2073686f, 0x6332762e},
            {0x05062124, 0x72746167, 0x696d6700},
            // The boot file of Wii games from the Wii U Menu: {title, name}
            {0x05062458, 0x05062344, 0x05062110},
            {0x05062454, 0x10004001, 0},
            {0x05062450, 0x00050010, 0},
    };

    enum class Redirection {
        Off,
        On,
        Unknown,
    };

    bool readWord(uint32_t address, uint32_t &value) {
        return Mocha_IOSUKernelRead32(address, &value) == MOCHA_RESULT_SUCCESS;
    }

    bool writeWord(uint32_t address, uint32_t value) {
        uint32_t now = 0;
        return Mocha_IOSUKernelWrite32(address, value) == MOCHA_RESULT_SUCCESS && readWord(address, now) && now == value;
    }

    Redirection unknown(const char *reason, uint32_t address, uint32_t value) {
        char text[80];
        snprintf(text, sizeof(text), "%s (%08x: %08x)", reason, static_cast<unsigned>(address), static_cast<unsigned>(value));
        sStatus = text;
        return Redirection::Unknown;
    }

    Redirection getRedirection() {
        size_t stock = 0, changed = 0;
        uint32_t now = 0;
        for (const Word &word : REDIRECTION) {
            if (!readWord(word.address, now)) {
                return unknown("No access to the system", word.address, 0);
            }
            if (now != word.stock && now != word.changed) {
                return unknown("Unknown system or other plugin", word.address, now);
            }
            stock += now == word.stock;
            changed += now == word.changed;
        }
        if (!readWord(SIGNATURE.address, now) || (now != SIGNATURE.stock && now != SIGNATURE.changed)) {
            return unknown("Unknown system or other plugin", SIGNATURE.address, now);
        }
        if (changed == std::size(REDIRECTION) && now == SIGNATURE.changed) {
            return Redirection::On;
        }
        return stock == std::size(REDIRECTION) ? Redirection::Off : unknown("Half changed by another plugin", SIGNATURE.address, now);
    }

    // Nintendo's file is used again. The entry of the table goes first.
    void turnOff() {
        for (size_t i = std::size(REDIRECTION); i-- > 0;) {
            writeWord(REDIRECTION[i].address, REDIRECTION[i].stock);
        }
    }

    bool turnOn() {
        // Stays changed when it is turned off: it only skips a check, and ProMote may use it as well.
        if (!writeWord(SIGNATURE.address, SIGNATURE.changed)) {
            return false;
        }
        for (const Word &word : REDIRECTION) {
            if (!writeWord(word.address, word.changed)) {
                turnOff();
                return false;
            }
        }
        return true;
    }

    class Storage {
    public:
        Storage() {
            FSAInit();
            mClient = FSAAddClient(nullptr);
            mReady  = mClient > 0 && Mocha_UnlockFSClientEx(mClient) == MOCHA_RESULT_SUCCESS;
        }
        ~Storage() {
            if (mClient > 0) {
                FSADelClient(mClient);
            }
        }
        Storage(const Storage &)            = delete;
        Storage &operator=(const Storage &) = delete;

        bool mount(const char *device, const char *path) {
            return mReady && FSAMount(mClient, device, path, FSA_MOUNT_FLAG_LOCAL_MOUNT, nullptr, 0) == FS_ERROR_OK;
        }
        void unmount(const char *path) {
            FSAUnmount(mClient, path, FSA_UNMOUNT_FLAG_NONE);
        }
        bool hasRoom(const char *path, uint64_t bytes) {
            uint64_t room = 0;
            return FSAGetFreeSpaceSize(mClient, path, &room) == FS_ERROR_OK && room >= bytes;
        }

        std::vector<uint8_t> read(const char *path) {
            std::vector<uint8_t> data;
            FSAFileHandle file;
            FSAStat stat;
            if (FSAOpenFileEx(mClient, path, "r", static_cast<FSMode>(0), FS_OPEN_FLAG_NONE, 0, &file) != FS_ERROR_OK) {
                return data;
            }
            if (FSAGetStatFile(mClient, file, &stat) == FS_ERROR_OK && stat.size > 0 && stat.size <= ROOM) {
                if (void *buffer = memalign(0x40, (stat.size + 0x3F) & ~0x3Fu)) {
                    if (FSAReadFile(mClient, buffer, 1, stat.size, file, 0) == static_cast<FSError>(stat.size)) {
                        const auto *bytes = static_cast<const uint8_t *>(buffer);
                        data.assign(bytes, bytes + stat.size);
                    }
                    free(buffer);
                }
            }
            FSACloseFile(mClient, file);
            return data;
        }

        bool write(const char *path, const std::vector<uint8_t> &data) {
            FSAFileHandle file;
            void *buffer = memalign(0x40, (data.size() + 0x3F) & ~0x3Fu);
            if (!buffer) {
                return false;
            }
            memcpy(buffer, data.data(), data.size());
            bool done = false;
            if (FSAOpenFileEx(mClient, path, "w", static_cast<FSMode>(0x666), FS_OPEN_FLAG_NONE, 0, &file) == FS_ERROR_OK) {
                done = FSAWriteFile(mClient, buffer, 1, data.size(), file, 0) == static_cast<FSError>(data.size());
                done = FSACloseFile(mClient, file) == FS_ERROR_OK && done;
            }
            free(buffer);
            return done && read(path) == data;
        }

    private:
        FSAClientHandle mClient = 0;
        bool mReady             = false;
    };

    bool changeBootFile(Storage &storage, Redirection before) {
        std::vector<uint8_t> file;
        if (before == Redirection::On) {
            file = storage.read(RAM_FILE);
        } else if (storage.mount("/dev/slc01", SLC_MOUNT)) {
            file = storage.read(STOCK_FILE);
            storage.unmount(SLC_MOUNT);
        }
        if (file.empty()) {
            sStatus = "The boot file was not read";
            return false;
        }

        // Usually nothing has changed since the previous app.
        if (before == Redirection::On && file.size() > HEADER_SIZE && std::equal(sOurHeader.begin(), sOurHeader.end(), file.begin()) &&
            !sOurHeader.empty()) {
            return true;
        }

        WiiUConsoleOTP otp;
        if (Mocha_ReadOTP(&otp) != MOCHA_RESULT_SUCCESS) {
            sStatus = "No access to the console's key";
            return false;
        }
        const std::string host    = ALIVE_HOST;
        const std::string request = "GET /wii?alive=" + sId + " HTTP/1.0\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
        const BootFileResult result = addAliveToBootFile(file, otp.wiiUBank.starbuckAncastKey, {host, request});
        memset(&otp, 0, sizeof(otp));
        if (result == BootFileResult::AlreadyDone) {
            return true;
        }
        if (result != BootFileResult::Changed) {
            sStatus = "Unknown version of the boot file";
            return false;
        }
        if (!storage.hasRoom(RAM_MOUNT, before == Redirection::On ? 0 : ROOM)) {
            sStatus = "No room on the RAM disk";
            return false;
        }

        // Nothing may point to the file while it is written.
        if (before == Redirection::On) {
            turnOff();
        }
        sStatus = "The boot file was not written";
        if (!storage.write(RAM_FILE, file)) {
            return false;
        }
        sStatus = "The system was not changed";
        if (!turnOn()) {
            return false;
        }
        sOurHeader.assign(file.begin(), file.begin() + HEADER_SIZE);
        return true;
    }

#ifdef ALIVE_LOG
    std::string sLastGame = "not read yet";

    // Test builds only: what ../alive/alive.c wrote during the last Wii game
    void readLastGame(Storage &storage) {
        if (!storage.mount("/dev/slccmpt01", "/vol/protarpc_cmpt")) {
            sLastGame = "the Wii storage did not open";
            return;
        }
        const auto data = storage.read("/vol/protarpc_cmpt/shared2/sys/protarpc.bin");
        storage.unmount("/vol/protarpc_cmpt");
        if (data.size() < 12) {
            sLastGame = "nothing reported yet";
            return;
        }
        uint32_t words[10] = {};
        memcpy(words, data.data(), std::min(sizeof(words), data.size()));
        char line[160];
        if (words[0] == 0) {
            snprintf(line, sizeof(line), "started, but no step yet (%u)", static_cast<unsigned>(words[2]));
        } else if (words[1] == 0x7FFFFFFF) {
            snprintf(line, sizeof(line), "stuck at step %u of 9 (%u)", static_cast<unsigned>(words[0]), static_cast<unsigned>(words[2]));
        } else {
            snprintf(line, sizeof(line), "step %u of 9, result %d (%u)", static_cast<unsigned>(words[0]),
                     static_cast<int>(words[1]), static_cast<unsigned>(words[2]));
        }
        sLastGame = line;
        if (data.size() >= sizeof(words)) {
            snprintf(line, sizeof(line), " kd %d/%d/%d ip %d/%d/%d t%u", static_cast<int>(words[3]), static_cast<int>(words[4]),
                     static_cast<int>(words[5]), static_cast<int>(words[6]), static_cast<int>(words[7]), static_cast<int>(words[8]),
                     static_cast<unsigned>(words[9]));
            sLastGame += line;
        }
    }
#endif
} // namespace

void prepareWiiAlive(const std::string &secret) {
    std::lock_guard<std::mutex> lock(sMutex);
    if (sId.empty()) {
        sId = sha1Hex(secret + std::to_string(OSGetTime()) + std::to_string(OSGetSystemTime())).substr(0, 32);
    }

    // Again at every start of an app: ProMote makes the file anew when its settings change.
    sReady = false;
    // Opened for every app: what Mocha opens belongs to one app, and is not valid in the next.
    if (Mocha_InitLibrary() != MOCHA_RESULT_SUCCESS) {
        sStatus = "Mocha is not available";
        return;
    }
    const Redirection before = getRedirection();
    Storage storage;
    if (before == Redirection::Unknown) {
        // getRedirection() has set the status.
    } else if (!storage.mount("/dev/ramdisk01", RAM_MOUNT)) {
        sStatus = "The RAM disk did not open";
    } else {
        sReady = changeBootFile(storage, before);
        storage.unmount(RAM_MOUNT);
        if (sReady) {
            sStatus = "Ready";
        }
    }
    if (!sReady) {
        DEBUG_FUNCTION_LINE_ERR("Wii games cannot report: %s", sStatus.c_str());
    }
#ifdef ALIVE_LOG
    readLastGame(storage);
#endif
    Mocha_DeInitLibrary();
}

std::string wiiAliveId() {
    std::lock_guard<std::mutex> lock(sMutex);
    return sReady ? sId : "";
}

std::string wiiAliveStatus() {
    std::lock_guard<std::mutex> lock(sMutex);
    return sStatus;
}

#ifdef ALIVE_LOG
std::string wiiAliveLastGame() {
    std::lock_guard<std::mutex> lock(sMutex);
    return sLastGame;
}

void showWiiAliveTest() {
    const std::string text = "ProtaRPC test: " + wiiAliveStatus() + ". Last Wii game: " + wiiAliveLastGame();
    if (FILE *file = fopen("fs:/vol/external01/wiiu/protarpc-wii.txt", "a")) {
        fprintf(file, "%s\n", text.c_str());
        fclose(file);
    }
    // Long enough to read, and kept until it can be shown.
    NotificationModule_SetDefaultValue(NOTIFICATION_MODULE_NOTIFICATION_TYPE_INFO, NOTIFICATION_MODULE_DEFAULT_OPTION_KEEP_UNTIL_SHOWN, true);
    NotificationModule_SetDefaultValue(NOTIFICATION_MODULE_NOTIFICATION_TYPE_INFO, NOTIFICATION_MODULE_DEFAULT_OPTION_DURATION_BEFORE_FADE_OUT, 20.0f);
    NotificationModule_AddInfoNotification(text.c_str());
}
#endif
