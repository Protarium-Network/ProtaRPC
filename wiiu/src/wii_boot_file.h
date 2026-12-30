// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum class BootFileResult {
    Changed,
    AlreadyDone,
    Unknown, // another version, or changed in a way we do not know
};

struct AliveConfig {
    std::string host;    // at most 55 characters
    std::string request; // at most 191 characters
};

// Puts the signal of ../alive into c2w.img, the program that starts Wii games from the Wii U Menu.
// The file may be Nintendo's, or have been changed by ProMote before. stockSha1 is only for tests.
BootFileResult addAliveToBootFile(std::vector<uint8_t> &file, const uint8_t key[16], const AliveConfig &config,
                                  const uint8_t *stockSha1 = nullptr);

// Uses the SHA-1 of a text as an ID that cannot be guessed.
std::string sha1Hex(const std::string &text);
