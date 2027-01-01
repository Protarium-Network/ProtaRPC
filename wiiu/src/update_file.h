#pragma once

#include <cstdint>
#include <string>

// The parts of the updater that do not need a console, so they can be tested on a computer.

constexpr const char *UPDATE_FILE_NAME = "ProtaRPC.wps";

struct Release {
    std::string version; // the tag, such as v1.8.0
    std::string sha256;
    uint32_t size = 0;
};

/** Reads the answer of GitHub about the latest release. False if it is not complete. **/
bool parseRelease(const std::string &json, Release &release);

/** Only for versions such as v1.8.0. Anything else is never newer. **/
bool isNewerVersion(const std::string &version, const std::string &current);

std::string sha256(const std::string &data);

/** Whether this is exactly the plugin of the release. **/
bool isReleaseFile(const std::string &data, const Release &release);

/** The path of the plugin in this folder, also if it was renamed a little. Empty if there is none or more than one. **/
std::string findPluginFile(const std::string &folder);

/** Writes the new file next to the plugin and checks it. Nothing of the plugin changes yet. **/
bool writeNewFile(const std::string &pluginPath, const std::string &data);

/** Puts the new file in the place of the plugin. Only renames, so it takes a moment. **/
bool swapInNewFile(const std::string &pluginPath);
