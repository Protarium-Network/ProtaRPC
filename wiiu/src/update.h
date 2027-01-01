#pragma once

#include <string>

/** While the plugin is loaded: asks Aroma in which folder the plugins are. **/
void initUpdate(const char *currentVersion);

/** False in a plugin for another server. **/
bool hasUpdates();

/** An update that was busy in the previous app ended together with it. **/
void resetUpdate();

/** Looks for a new version and installs it. This takes a while, so call it from a thread of its own. **/
void runUpdate(bool askedByUser);

/** False once it is known whether there is a new version, until the console restarts. **/
bool needsUpdateCheck();

/** Before an app ends: the plugin may be between its old and its new file. **/
void waitForUpdateSwap();

/** Shows how it ended. Call it when nothing covers the notifications, such as the plugin menu. **/
void showUpdateNotice();

/** For in the menu of the plugin. **/
std::string updateStatus();
