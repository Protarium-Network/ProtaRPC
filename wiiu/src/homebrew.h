#pragma once

#include <cstdint>
#include <string>

struct HomebrewInfo {
    // Fixed buffers: this lives in a global and has to survive switching between apps.
    char name[256]   = {};
    char author[256] = {};
    // Where the icon is: the path on the SD card of the running .wuhb, or the ID of an installed title.
    // Neither is set for a .rpx, which has no icon.
    char bundle[0x280]      = {};
    uint64_t installedTitle = 0;
};

void initHomebrew();
void deinitHomebrew();

// Fills info if the running app is a .wuhb or .rpx from the SD card.
bool getHomebrewFromSD(HomebrewInfo &info);

// Fills info with the name an installed title has on this console.
bool getInstalledTitle(uint64_t titleId, HomebrewInfo &info);

// Reads the raw iconTex.tga of the app.
bool readIcon(const HomebrewInfo &info, std::string &icon);

// True for Wii and GameCube games: they restart the console in Wii mode, where no plugin runs.
bool isWiiTitle(uint64_t titleId);
