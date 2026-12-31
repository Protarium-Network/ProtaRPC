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
    constexpr uint64_t ROOM          = 0x100000;
    constexpr size_t HEADER_SIZE     = 0x200;

    std::mutex sMutex;
    std::string sId;
    // Words of MCP (system 5.5.x). The entry of the table goes last, when everything it needs is there.
    struct Word {
        uint32_t address, stock, changed;
    };
    constexpr Word SIGNATURE     = {0x0500A818, 0xf04efcca, 0x20002000};
    constexpr Word GAME_WORDS[]  = {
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
    constexpr Word WII_MODE_WORDS[] = {
            // A name may be a whole path here too.
            {0x050089C0, 0x2902d129, 0x290246c0},
            // Another log line becomes "/vol/system_ram/c2w.img".
            {0x050620EC, 0x4d43502d, 0x2f766f6c},
            {0x050620F0, 0x434d5054, 0x2f737973},
            {0x050620F4, 0x3a20436c, 0x74656d5f},
            {0x050620F8, 0x65616e69, 0x72616d2f},
            {0x050620FC, 0x6e673a20, 0x6332772e},
            {0x05062100, 0x25303878, 0x696d6700},
            // The boot file of the Wii Menu
            {0x050623C8, 0x05062344, 0x050620EC},
            {0x050623C4, 0x10004000, 0},
            {0x050623C0, 0x00050010, 0},
    };

    struct Target {
        BootFile which;
        const char *stockFile;
        const char *ramFile;
        const Word *words;
        size_t count;
        bool ready                      = false;
        std::string status              = "Not started";
        std::vector<uint8_t> ourHeader = {}; // of the file as we left it, with its SHA-1
    };
    Target sGame{BootFile::Game, "/vol/protarpc_slc/sys/title/00050010/10004001/code/c2w.img", "/vol/protarpc_ram/sys/c2v.img",
                 GAME_WORDS, std::size(GAME_WORDS)};
    Target sWiiMode{BootFile::WiiMode, "/vol/protarpc_slc/sys/title/00050010/10004000/code/c2w.img", "/vol/protarpc_ram/sys/c2w.img",
                    WII_MODE_WORDS, std::size(WII_MODE_WORDS)};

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

    Redirection unknown(Target &target, const char *reason, uint32_t address, uint32_t value) {
        char text[80];
        snprintf(text, sizeof(text), "%s (%08x: %08x)", reason, static_cast<unsigned>(address), static_cast<unsigned>(value));
        target.status = text;
        return Redirection::Unknown;
    }

    Redirection getRedirection(Target &target) {
        size_t stock = 0, changed = 0;
        uint32_t now = 0;
        for (size_t i = 0; i < target.count; i++) {
            const Word &word = target.words[i];
            if (!readWord(word.address, now)) {
                return unknown(target, "No access to the system", word.address, 0);
            }
            if (now != word.stock && now != word.changed) {
                return unknown(target, "Unknown system or other plugin", word.address, now);
            }
            stock += now == word.stock;
            changed += now == word.changed;
        }
        if (!readWord(SIGNATURE.address, now) || (now != SIGNATURE.stock && now != SIGNATURE.changed)) {
            return unknown(target, "Unknown system or other plugin", SIGNATURE.address, now);
        }
        if (changed == target.count && now == SIGNATURE.changed) {
            return Redirection::On;
        }
        return stock == target.count ? Redirection::Off : unknown(target, "Half changed by another plugin", SIGNATURE.address, now);
    }

    // Nintendo's file is used again. The entry of the table goes first.
    void turnOff(const Target &target) {
        for (size_t i = target.count; i-- > 0;) {
            writeWord(target.words[i].address, target.words[i].stock);
        }
    }

    bool turnOn(const Target &target) {
        // Stays changed when it is turned off: it only skips a check, and ProMote may use it as well.
        if (!writeWord(SIGNATURE.address, SIGNATURE.changed)) {
            return false;
        }
        for (size_t i = 0; i < target.count; i++) {
            const Word &word = target.words[i];
            if (!writeWord(word.address, word.changed)) {
                turnOff(target);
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

    bool changeBootFile(Storage &storage, Target &target, Redirection before) {
        std::vector<uint8_t> file;
        if (before == Redirection::On) {
            file = storage.read(target.ramFile);
        } else if (storage.mount("/dev/slc01", SLC_MOUNT)) {
            file = storage.read(target.stockFile);
            storage.unmount(SLC_MOUNT);
        }
        if (file.empty()) {
            target.status = "The boot file was not read";
            return false;
        }

        // Usually nothing has changed since the previous app.
        if (before == Redirection::On && file.size() > HEADER_SIZE && std::equal(target.ourHeader.begin(), target.ourHeader.end(), file.begin()) &&
            !target.ourHeader.empty()) {
            return true;
        }

        WiiUConsoleOTP otp;
        if (Mocha_ReadOTP(&otp) != MOCHA_RESULT_SUCCESS) {
            target.status = "No access to the console's key";
            return false;
        }
        const std::string host    = ALIVE_HOST;
        const std::string request = "GET /wii?alive=" + sId + " HTTP/1.0\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
        const BootFileResult result = addAliveToBootFile(target.which, file, otp.wiiUBank.starbuckAncastKey, {host, request});
        memset(&otp, 0, sizeof(otp));
        if (result == BootFileResult::AlreadyDone) {
            return true;
        }
        if (result != BootFileResult::Changed) {
            target.status = "Unknown version of the boot file";
            return false;
        }
        if (!storage.hasRoom(RAM_MOUNT, before == Redirection::On ? 0 : ROOM)) {
            target.status = "No room on the RAM disk";
            return false;
        }

        // Nothing may point to the file while it is written.
        if (before == Redirection::On) {
            turnOff(target);
        }
        target.status = "The boot file was not written";
        if (!storage.write(target.ramFile, file)) {
            return false;
        }
        target.status = "The system was not changed";
        if (!turnOn(target)) {
            return false;
        }
        target.ourHeader.assign(file.begin(), file.begin() + HEADER_SIZE);
        return true;
    }

#ifdef ALIVE_LOG
    std::string sLastGame = "not read yet";
    std::string sLastWiiMode;
    std::string sWiiModeList; // every IOS, for the text file

    std::string describe(const std::vector<uint8_t> &data) {
        if (data.size() < 48) {
            return "nothing reported yet";
        }
        uint32_t words[16] = {};
        memcpy(words, data.data(), std::min(sizeof(words), data.size()));
        const auto value = [&words](size_t i) { return static_cast<int>(words[i]); };
        char line[200];
        if (words[0] == 0) {
            snprintf(line, sizeof(line), "started, but no step yet (%d)", value(2));
        } else if (words[1] == 0x7FFFFFFF) {
            snprintf(line, sizeof(line), "stuck at step %d of 9 (%d)", value(0), value(2));
        } else {
            snprintf(line, sizeof(line), "step %d of 9, result %d (%d)", value(0), value(1), value(2));
        }
        std::string text = line;
        snprintf(line, sizeof(line), " kd %d/%d/%d ip %d/%d/%d b%d n%d t%d", value(3), value(4), value(5), value(6), value(7), value(8),
                 value(9), value(10), value(11));
        return text + line;
    }

    // Test builds only: what ../alive/alive.c wrote during the last Wii game, and in Wii mode
    void readLastGame(Storage &storage) {
        if (!storage.mount("/dev/slccmpt01", "/vol/protarpc_cmpt")) {
            sLastGame = "the Wii storage did not open";
            return;
        }
        const std::string path = "/vol/protarpc_cmpt/shared2/sys/protarpc.";
        sLastGame              = describe(storage.read((path + "bin").c_str()));
        sLastWiiMode.clear();
        sWiiModeList.clear();
        // The first IOS of the last time tells which files belong to it. Others can be older.
        uint32_t id = 0;
        if (const auto first = storage.read((path + "1").c_str()); first.size() >= 64) {
            memcpy(&id, first.data() + 56, sizeof(id));
        }
        std::vector<std::pair<uint32_t, std::string>> list;
        for (int i = 0; i < 16; i++) {
            const auto data = storage.read((path + "0123456789abcdef"[i]).c_str());
            if (data.size() < 64) {
                continue;
            }
            uint32_t words[16];
            memcpy(words, data.data(), sizeof(words));
            char line[96];
            snprintf(line, sizeof(line), "#%u IOS%u title %08x run %08x: ", static_cast<unsigned>(words[13]), static_cast<unsigned>(words[12]),
                     static_cast<unsigned>(words[15]), static_cast<unsigned>(words[14]));
            sWiiModeList += "  " + (line + describe(data)) + "\n";
            if (words[14] != id) {
                continue;
            }
            // Short, so that all of them fit in the notification: number:IOS=step(result)
            if (words[0] == 0) {
                snprintf(line, sizeof(line), "%u:%u=-", static_cast<unsigned>(words[13]), static_cast<unsigned>(words[12]));
            } else if (words[1] == 0x7FFFFFFF) {
                snprintf(line, sizeof(line), "%u:%u=%u?", static_cast<unsigned>(words[13]), static_cast<unsigned>(words[12]), static_cast<unsigned>(words[0]));
            } else {
                snprintf(line, sizeof(line), "%u:%u=%u(%d)", static_cast<unsigned>(words[13]), static_cast<unsigned>(words[12]),
                         static_cast<unsigned>(words[0]), static_cast<int>(words[1]));
            }
            // With the homebrew program that ran, if any
            const std::string app(reinterpret_cast<const char *>(words + 8), 12);
            list.emplace_back(words[13], line + (words[0] == 9 && app[0] ? " " + std::string(app.c_str()) : ""));
        }
        std::sort(list.begin(), list.end());
        for (const auto &entry : list) {
            sLastWiiMode += entry.second + "  ";
        }
        storage.unmount("/vol/protarpc_cmpt");
    }
#endif
} // namespace

void prepareWiiAlive(const std::string &secret, bool games, bool wiiMode) {
    std::lock_guard<std::mutex> lock(sMutex);
    if (sId.empty()) {
        sId = sha1Hex(secret + std::to_string(OSGetTime()) + std::to_string(OSGetSystemTime())).substr(0, 32);
    }

    // Again at every start of an app: ProMote makes the files anew when its settings change.
    sGame.ready = sWiiMode.ready = false;
    // Opened for every app: what Mocha opens belongs to one app, and is not valid in the next.
    if (Mocha_InitLibrary() != MOCHA_RESULT_SUCCESS) {
        sGame.status = sWiiMode.status = "Mocha is not available";
        return;
    }
    {
        Storage storage;
        for (Target *target : {&sGame, &sWiiMode}) {
            if (!(target == &sGame ? games : wiiMode)) {
                continue;
            }
            const Redirection before = getRedirection(*target);
            if (before == Redirection::Unknown) {
                // getRedirection() has set the status.
            } else if (!storage.mount("/dev/ramdisk01", RAM_MOUNT)) {
                target->status = "The RAM disk did not open";
            } else {
                target->ready = changeBootFile(storage, *target, before);
                storage.unmount(RAM_MOUNT);
                if (target->ready) {
                    target->status = "Ready";
                }
            }
            if (!target->ready) {
                DEBUG_FUNCTION_LINE_ERR("Wii games cannot report: %s", target->status.c_str());
            }
        }
#ifdef ALIVE_LOG
        readLastGame(storage);
#endif
    }
    Mocha_DeInitLibrary();
}

std::string wiiAliveId() {
    std::lock_guard<std::mutex> lock(sMutex);
    return sGame.ready || sWiiMode.ready ? sId : "";
}

std::string wiiAliveStatus(bool wiiMode) {
    std::lock_guard<std::mutex> lock(sMutex);
    return (wiiMode ? sWiiMode : sGame).status;
}

#ifdef ALIVE_LOG
std::string wiiAliveLastGame() {
    std::lock_guard<std::mutex> lock(sMutex);
    return sLastGame;
}

void showWiiAliveTest() {
    std::string text = "ProtaRPC test: " + wiiAliveStatus(false) + " / " + wiiAliveStatus(true) + ". ";
    std::string list;
    {
        std::lock_guard<std::mutex> lock(sMutex);
        text += sLastWiiMode.empty() ? "Last Wii game: " + sLastGame : "Wii mode: " + sLastWiiMode;
        list = "  Last Wii game: " + sLastGame + "\n" + sWiiModeList;
    }
    if (FILE *file = fopen("fs:/vol/external01/wiiu/protarpc-wii.txt", "a")) {
        fprintf(file, "%s\n%s", text.c_str(), list.c_str());
        fclose(file);
    }
    // Long enough to read, and kept until it can be shown.
    NotificationModule_SetDefaultValue(NOTIFICATION_MODULE_NOTIFICATION_TYPE_INFO, NOTIFICATION_MODULE_DEFAULT_OPTION_KEEP_UNTIL_SHOWN, true);
    NotificationModule_SetDefaultValue(NOTIFICATION_MODULE_NOTIFICATION_TYPE_INFO, NOTIFICATION_MODULE_DEFAULT_OPTION_DURATION_BEFORE_FADE_OUT, 20.0f);
    NotificationModule_AddInfoNotification(text.c_str());
}
#endif
