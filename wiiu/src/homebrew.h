#pragma once

#include <cstdint>
#include <string>

struct HomebrewInfo {
    // Fixed buffers: this lives in a global and has to survive switching between apps.
    char name[256]   = {};
    char author[256] = {};
    // Path on the SD card of the running .wuhb, empty if there is no icon to read.
    char bundle[0x280] = {};
};

void initHomebrew();
void deinitHomebrew();

// Fills info if the running app is a .wuhb or .rpx from the SD card.
bool getHomebrewFromSD(HomebrewInfo &info);

// Fills info with the name an installed title has on this console.
bool getInstalledTitle(uint64_t titleId, HomebrewInfo &info);

// Reads the raw iconTex.tga out of a .wuhb.
bool readBundleIcon(const char *bundle, std::string &icon);
