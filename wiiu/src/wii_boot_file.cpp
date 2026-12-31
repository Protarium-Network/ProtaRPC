// SPDX-License-Identifier: GPL-2.0-or-later
//
// The places in this file and the piece that is put there (../alive/boot.S) come from ProMote, by yossariano:
// https://github.com/yossariano/fakemote-wiiupro (GPL-2.0-or-later)
#include "wii_boot_file.h"
#include "alive_bin.h"
#include <algorithm>
#include <array>
#include <cstring>

namespace {
    constexpr size_t HEADER      = 0x200;
    constexpr size_t SECOND_PART = 0x54; // from the ELF header: its second program header
    constexpr size_t BOOT_ROOM   = 0x440;
    constexpr size_t BLOB_AT     = 0xF800; // from ELF: debug information that nothing loads
    constexpr size_t BLOB_ROOM   = 0x20000;
    constexpr uint32_t BLOB_MEM  = 0x01700000;
    constexpr uint32_t RUNS_AT   = 0x01200000; // where the blob is when it is called
    constexpr uint32_t MAGIC[2]  = {0x50525043, 0x414C4956}; // "PRPCALIV"

    struct Words {
        const uint32_t *data;
        size_t size;
    };
    struct Target {
        uint8_t sha1[20]; // of Nintendo's file, without its header
        size_t body;
        size_t elf;
        uint32_t length, sections; // of the program, and where its list of sections is
        size_t bootAt;             // text that nothing prints
        struct {
            uint32_t at, was, to;
        } calls[3];
        Words boot, blob;
        uint32_t entry, before; // in the blob
        Words configs;
    };
    const Target GAME = {
            {0xd0, 0xf3, 0x00, 0x94, 0x23, 0x21, 0xa3, 0x61, 0xe8, 0x50, 0x90, 0xd2, 0x55, 0x44, 0x8c, 0xb5, 0x65, 0xb0, 0xa9, 0x67},
            0x37000,
            0x804,
            0x7678,
            0x314A0,
            0xECE8,
            {{0x973C, 0xEB00139D, BOOT_A}, {0x974C, 0xEBFFFF75, BOOT_B}, {0x9CD8, 0xE3A02401, BOOT_C}},
            {ALIVE_BOOT, std::size(ALIVE_BOOT)},
            {ALIVE_BLOB, std::size(ALIVE_BLOB)},
            0,
            ALIVE_BEFORE,
            {ALIVE_CONFIGS, std::size(ALIVE_CONFIGS)},
    };
    const Target WII_MODE = {
            {0x07, 0xd8, 0x60, 0xa3, 0xdb, 0xe2, 0xa6, 0x73, 0x70, 0x7b, 0xde, 0x04, 0x40, 0xea, 0x10, 0xdb, 0x78, 0x28, 0xb1, 0x1f},
            0x36000,
            0x7C4,
            0x73A0,
            0x309A8,
            0xEAD0,
            {{0x96A0, 0xEB001343, BOOT_A}, {0x96B0, 0xEBFFFF84, BOOT_B}, {0x9C3C, 0xE3A02401, BOOT_C}},
            {ALIVE_BOOT_WII, std::size(ALIVE_BOOT_WII)},
            {RELOAD_BLOB, std::size(RELOAD_BLOB)},
            RELOAD_ENTRY,
            RELOAD_BEFORE,
            {RELOAD_CONFIGS, std::size(RELOAD_CONFIGS)},
    };

    uint32_t get32(const uint8_t *p) {
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }

    void put32(uint8_t *p, uint32_t v) {
        for (int i = 0; i < 4; i++) {
            p[i] = uint8_t(v >> (24 - 8 * i));
        }
    }

    uint32_t rotate(uint32_t v, int by) {
        return v << by | v >> (32 - by);
    }

    std::array<uint8_t, 20> sha1(const uint8_t *data, size_t size) {
        uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
        const auto block = [&h](const uint8_t *p) {
            uint32_t w[80];
            for (int i = 0; i < 16; i++) {
                w[i] = get32(p + 4 * i);
            }
            for (int i = 16; i < 80; i++) {
                w[i] = rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            }
            uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
            for (int i = 0; i < 80; i++) {
                uint32_t f, k;
                if (i < 20) {
                    f = (b & c) | (~b & d), k = 0x5A827999;
                } else if (i < 40) {
                    f = b ^ c ^ d, k = 0x6ED9EBA1;
                } else if (i < 60) {
                    f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
                } else {
                    f = b ^ c ^ d, k = 0xCA62C1D6;
                }
                const uint32_t next = rotate(a, 5) + f + e + k + w[i];
                e = d, d = c, c = rotate(b, 30), b = a, a = next;
            }
            h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
        };

        size_t done = 0;
        for (; size - done >= 64; done += 64) {
            block(data + done);
        }
        uint8_t last[128] = {};
        const size_t left = size - done;
        if (left) {
            memcpy(last, data + done, left);
        }
        last[left]       = 0x80;
        const size_t end = left < 56 ? 64 : 128;
        put32(last + end - 8, uint32_t(uint64_t(size) >> 29));
        put32(last + end - 4, uint32_t(size << 3));
        block(last);
        if (end == 128) {
            block(last + 64);
        }
        std::array<uint8_t, 20> sum;
        for (int i = 0; i < 5; i++) {
            put32(sum.data() + 4 * i, h[i]);
        }
        return sum;
    }

    // AES-128 in CBC mode. The first block comes out with a wrong vector, but goes back the same way.
    class Aes {
    public:
        explicit Aes(const uint8_t key[16]) {
            uint8_t p = 1, q = 1;
            do {
                p = p ^ uint8_t(p << 1) ^ (p & 0x80 ? 0x1B : 0);
                q ^= q << 1, q ^= q << 2, q ^= q << 4;
                q ^= q & 0x80 ? 0x09 : 0;
                const auto left = [q](int by) { return uint8_t(q << by | q >> (8 - by)); };
                sbox[p]         = q ^ left(1) ^ left(2) ^ left(3) ^ left(4) ^ 0x63;
            } while (p != 1);
            sbox[0] = 0x63;
            for (int i = 0; i < 256; i++) {
                inverse[sbox[i]] = uint8_t(i);
                for (int k = 0; k < 4; k++) {
                    constexpr uint8_t FACTORS[4] = {9, 11, 13, 14};
                    times[k][i]                  = multiply(uint8_t(i), FACTORS[k]);
                }
            }
            memcpy(round, key, 16);
            uint8_t constant = 1;
            for (int i = 16; i < 176; i += 4) {
                uint8_t t[4];
                memcpy(t, round + i - 4, 4);
                if (i % 16 == 0) {
                    const uint8_t first = t[0];
                    t[0]                = sbox[t[1]] ^ constant;
                    t[1]                = sbox[t[2]];
                    t[2]                = sbox[t[3]];
                    t[3]                = sbox[first];
                    constant            = multiply(constant, 2);
                }
                for (int k = 0; k < 4; k++) {
                    round[i + k] = round[i + k - 16] ^ t[k];
                }
            }
        }

        ~Aes() {
            std::fill(std::begin(round), std::end(round), 0);
        }

        void decrypt(uint8_t *data, size_t size) const {
            uint8_t before[16] = {}, now[16];
            for (; size >= 16; size -= 16, data += 16) {
                memcpy(now, data, 16);
                addRound(data, 10);
                for (int r = 9; r >= 0; r--) {
                    uint8_t t[16];
                    for (int i = 0; i < 16; i++) {
                        t[(i + 4 * (i % 4)) % 16] = inverse[data[i]];
                    }
                    memcpy(data, t, 16);
                    addRound(data, r);
                    for (int c = 0; r && c < 16; c += 4) {
                        const uint8_t a = data[c], b = data[c + 1], d = data[c + 2], e = data[c + 3];
                        data[c]     = times[3][a] ^ times[1][b] ^ times[2][d] ^ times[0][e];
                        data[c + 1] = times[0][a] ^ times[3][b] ^ times[1][d] ^ times[2][e];
                        data[c + 2] = times[2][a] ^ times[0][b] ^ times[3][d] ^ times[1][e];
                        data[c + 3] = times[1][a] ^ times[2][b] ^ times[0][d] ^ times[3][e];
                    }
                }
                for (int i = 0; i < 16; i++) {
                    data[i] ^= before[i];
                }
                memcpy(before, now, 16);
            }
        }

        void encrypt(uint8_t *data, size_t size) const {
            uint8_t before[16] = {};
            for (; size >= 16; size -= 16, data += 16) {
                for (int i = 0; i < 16; i++) {
                    data[i] ^= before[i];
                }
                addRound(data, 0);
                for (int r = 1; r <= 10; r++) {
                    uint8_t t[16];
                    for (int i = 0; i < 16; i++) {
                        t[i] = sbox[data[(i + 4 * (i % 4)) % 16]];
                    }
                    for (int c = 0; c < 16; c += 4) {
                        const uint8_t all = t[c] ^ t[c + 1] ^ t[c + 2] ^ t[c + 3];
                        for (int i = 0; i < 4; i++) {
                            const uint8_t pair = t[c + i] ^ t[c + (i + 1) % 4];
                            data[c + i]        = r == 10 ? t[c + i] : t[c + i] ^ all ^ multiply(pair, 2);
                        }
                    }
                    addRound(data, r);
                }
                memcpy(before, data, 16);
            }
        }

    private:
        static uint8_t multiply(uint8_t a, uint8_t b) {
            uint8_t product = 0;
            for (; b; b >>= 1) {
                product ^= b & 1 ? a : 0;
                a = uint8_t(a << 1) ^ (a & 0x80 ? 0x1B : 0);
            }
            return product;
        }

        void addRound(uint8_t *data, int r) const {
            for (int i = 0; i < 16; i++) {
                data[i] ^= round[16 * r + i];
            }
        }

        uint8_t sbox[256], inverse[256], times[4][256], round[176];
    };

    uint32_t sumOf(const uint8_t *blob, size_t words) {
        uint32_t sum = 0;
        for (size_t i = 0; i < words; i++) {
            sum = get32(blob + 4 * i) + rotate(sum, 1);
        }
        return sum;
    }

    // The three words at the end of the boot piece: the size, sum and start of the blob
    uint8_t *findBlobInfo(const Target &target, uint8_t *file, size_t words) {
        for (size_t at = target.bootAt; words && at + 12 <= target.bootAt + BOOT_ROOM; at += 4) {
            const uint32_t entry = get32(file + at + 8);
            if (get32(file + at) == words && entry >= RUNS_AT && entry < RUNS_AT + 4 * words &&
                get32(file + at + 4) == sumOf(file + target.elf + BLOB_AT, words)) {
                return file + at;
            }
        }
        return nullptr;
    }

    bool isStock(const Target &target, const uint8_t *file) {
        for (const auto &call : target.calls) {
            if (get32(file + call.at) != call.was) {
                return false;
            }
        }
        for (int i = 0; i < 8; i++) {
            if (get32(file + target.elf + SECOND_PART + 4 * i)) {
                return false;
            }
        }
        return get32(file + target.elf + 0x2C) >> 16 == 1 && get32(file + target.elf + 0x20) == target.sections &&
               get32(file + target.bootAt) == 0x7076723A;
    }

    BootFileResult addBlob(const Target &target, uint8_t *file, const AliveConfig &config, bool stock) {
        uint8_t *elf  = file + target.elf;
        uint8_t *blob = elf + BLOB_AT;
        size_t words  = 0;
        uint8_t *info;

        if (get32(elf) != 0x7F454C46 || get32(elf + 0x1C) != 0x34 || get32(elf + 0x38) != 0x8000 ||
            get32(elf + 0x44) != target.length) {
            return BootFileResult::Unknown;
        }
        if (stock) {
            if (!isStock(target, file)) {
                return BootFileResult::Unknown;
            }
            for (const auto &call : target.calls) {
                put32(file + call.at, 0xEB000000 | ((target.bootAt + call.to - call.at - 8) >> 2 & 0xFFFFFF));
            }
            for (size_t i = 0; i < target.boot.size; i++) {
                put32(file + target.bootAt + 4 * i, target.boot.data[i]);
            }
            info = file + target.bootAt + 4 * (target.boot.size - 3);
        } else {
            const uint8_t *part = elf + SECOND_PART;
            const uint32_t size = get32(part + 16);
            if (get32(elf + 0x2C) >> 16 != 2 || get32(part) != 1 || get32(part + 4) != BLOB_AT ||
                get32(part + 8) != BLOB_MEM || (size & 3) || size > BLOB_ROOM || get32(part + 20) != size) {
                return BootFileResult::Unknown;
            }
            words = size / 4;
            for (size_t i = 0; i + 1 < words; i++) {
                if (get32(blob + 4 * i) == MAGIC[0] && get32(blob + 4 * i + 4) == MAGIC[1]) {
                    return BootFileResult::AlreadyDone;
                }
            }
            info = findBlobInfo(target, file, words);
            if (!info) {
                return BootFileResult::Unknown;
            }
        }

        const size_t all = words + target.blob.size;
        if (4 * all > BLOB_ROOM) {
            return BootFileResult::Unknown;
        }
        uint8_t *ours = blob + 4 * words;
        for (size_t i = 0; i < target.blob.size; i++) {
            put32(ours + 4 * i, target.blob.data[i]);
        }
        // Theirs is called first.
        put32(ours + target.before, words ? get32(info + 8) : 0);
        for (size_t i = 0; i < target.configs.size; i++) {
            const uint32_t at = target.configs.data[i];
            memcpy(ours + at + 8, config.host.c_str(), config.host.size() + 1);
            memcpy(ours + at + 64, config.request.c_str(), config.request.size() + 1);
        }

        const uint32_t part[8] = {1, BLOB_AT, BLOB_MEM, BLOB_MEM, uint32_t(4 * all), uint32_t(4 * all), 7, 4};
        for (int i = 0; i < 8; i++) {
            put32(elf + SECOND_PART + 4 * i, part[i]);
        }
        put32(elf + 0x2C, 2 << 16 | (get32(elf + 0x2C) & 0xFFFF));
        put32(info, all);
        put32(info + 4, sumOf(blob, all));
        put32(info + 8, RUNS_AT + 4 * words + target.entry);
        return BootFileResult::Changed;
    }
} // namespace

BootFileResult addAliveToBootFile(BootFile which, std::vector<uint8_t> &file, const uint8_t key[16], const AliveConfig &config,
                                  const uint8_t *stockSha1) {
    const Target &target = which == BootFile::Game ? GAME : WII_MODE;
    if (file.size() != HEADER + target.body || get32(file.data()) != 0xEFA282D9 || get32(file.data() + 0x1AC) != target.body ||
        config.host.size() > 55 || config.request.size() > 191) {
        return BootFileResult::Unknown;
    }
    uint8_t *body  = file.data() + HEADER;
    const auto sum = sha1(body, target.body);
    if (memcmp(sum.data(), file.data() + 0x1B0, sum.size()) != 0) {
        return BootFileResult::Unknown;
    }
    const bool stock = memcmp(sum.data(), stockSha1 ? stockSha1 : target.sha1, sum.size()) == 0;

    const Aes aes(key);
    aes.decrypt(body, target.body);
    const BootFileResult result = addBlob(target, file.data(), config, stock);
    aes.encrypt(body, target.body);
    const auto newSum = sha1(body, target.body);
    memcpy(file.data() + 0x1B0, newSum.data(), newSum.size());
    return result;
}

std::string sha1Hex(const std::string &text) {
    std::string hex;
    for (const uint8_t byte : sha1(reinterpret_cast<const uint8_t *>(text.data()), text.size())) {
        hex += "0123456789abcdef"[byte >> 4];
        hex += "0123456789abcdef"[byte & 15];
    }
    return hex;
}
