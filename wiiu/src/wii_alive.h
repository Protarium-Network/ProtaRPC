// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

// Lets Wii games tell the server that the console is still on (see ../alive): those from the Wii U
// Menu (games), and those that are started in Wii mode by RiftWii or a USB loader (wiiMode).
// Only in memory: after a restart of the console everything is Nintendo's again.
// Call it when an app starts, after all plugins are loaded. secret makes the ID impossible to guess.
void prepareWiiAlive(const std::string &secret, bool games, bool wiiMode);

// The ID the games will use, or empty when they cannot report.
std::string wiiAliveId();

// For the plugin's menu: "Ready", or why not.
std::string wiiAliveStatus(bool wiiMode);

#ifdef ALIVE_LOG
// Test builds only
std::string wiiAliveLastGame();
void showWiiAliveTest();
#endif
