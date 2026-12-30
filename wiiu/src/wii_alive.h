// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

// Lets Wii games from the Wii U Menu tell the server that the console is still on (see ../alive).
// Only in memory: after a restart of the console everything is Nintendo's again.
// Call it when an app starts, after all plugins are loaded. secret makes the ID impossible to guess.
void prepareWiiAlive(const std::string &secret);

// The ID the game will use, or empty when it cannot report.
std::string wiiAliveId();

// For the plugin's menu: "Ready", or why not.
std::string wiiAliveStatus();

#ifdef ALIVE_LOG
// Test builds only
std::string wiiAliveLastGame();
void showWiiAliveTest();
#endif
