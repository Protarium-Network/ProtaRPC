#include "update_file.h"

#include <dirent.h>
#include <strings.h>
#include <unistd.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
    constexpr uint32_t MIN_SIZE = 10 * 1024;
    constexpr uint32_t MAX_SIZE = 4 * 1024 * 1024;

    // The loader only looks at files that end with .wps, so it ignores these two.
    constexpr const char *NEW_ENDING = ".new";
    constexpr const char *OLD_ENDING = ".old";

    /** The text after `key` up to the closing quote. Quotes inside a text are escaped, so a text cannot look like a key. **/
    std::string textAfter(const std::string &json, const std::string &key, size_t from) {
        size_t start = json.find(key, from);
        if (start == std::string::npos) {
            return "";
        }
        start += key.size();
        const size_t end = json.find('"', start);
        return end == std::string::npos ? "" : json.substr(start, end - start);
    }

    bool parseVersion(const std::string &text, unsigned (&parts)[3]) {
        size_t at = 0;
        for (int i = 0; i < 3; i++) {
            if (at >= text.size() || text[at++] != (i == 0 ? 'v' : '.')) {
                return false;
            }
            const size_t start = at;
            parts[i]           = 0;
            while (at < text.size() && at - start < 4 && text[at] >= '0' && text[at] <= '9') {
                parts[i] = parts[i] * 10 + (text[at++] - '0');
            }
            if (at == start) {
                return false;
            }
        }
        return at == text.size();
    }

    bool readWholeFile(const std::string &path, std::string &out) {
        FILE *file = fopen(path.c_str(), "rb");
        if (!file) {
            return false;
        }
        out.clear();
        char buffer[4096];
        size_t count;
        while (out.size() <= MAX_SIZE && (count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
            out.append(buffer, count);
        }
        const bool ok = !ferror(file);
        fclose(file);
        return ok;
    }
} // namespace

bool parseRelease(const std::string &json, Release &release) {
    release         = {};
    release.version = textAfter(json, "\"tag_name\":\"", 0);

    const size_t asset = json.find(std::string("\"name\":\"") + UPDATE_FILE_NAME + "\"");
    if (asset == std::string::npos) {
        return false;
    }
    // What belongs to this file ends with its address.
    const size_t end        = json.find("\"browser_download_url\":", asset);
    const std::string about = json.substr(asset, end == std::string::npos ? end : end - asset);

    release.sha256    = textAfter(about, "\"digest\":\"sha256:", 0);
    const size_t size = about.find("\"size\":");
    if (size != std::string::npos) {
        release.size = strtoul(about.c_str() + size + strlen("\"size\":"), nullptr, 10);
    }

    unsigned parts[3];
    return parseVersion(release.version, parts) && release.sha256.size() == 64 && release.size >= MIN_SIZE && release.size <= MAX_SIZE;
}

bool isNewerVersion(const std::string &version, const std::string &current) {
    unsigned a[3], b[3];
    if (!parseVersion(version, a) || !parseVersion(current, b)) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (a[i] != b[i]) {
            return a[i] > b[i];
        }
    }
    return false;
}

std::string sha256(const std::string &data) {
    static constexpr uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    std::string message = data;
    message += '\x80';
    message.append((64 + 56 - message.size() % 64) % 64, '\0');
    const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
    for (int i = 7; i >= 0; i--) {
        message += static_cast<char>(bits >> (i * 8));
    }

    for (size_t block = 0; block < message.size(); block += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++) {
            const auto *p = reinterpret_cast<const uint8_t *>(message.data()) + block + i * 4;
            w[i]          = static_cast<uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3];
        }
        for (int i = 16; i < 64; i++) {
            const uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i]              = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t v[8];
        memcpy(v, h, sizeof(v));
        for (int i = 0; i < 64; i++) {
            const uint32_t s1 = std::rotr(v[4], 6) ^ std::rotr(v[4], 11) ^ std::rotr(v[4], 25);
            const uint32_t t1 = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            const uint32_t s0 = std::rotr(v[0], 2) ^ std::rotr(v[0], 13) ^ std::rotr(v[0], 22);
            const uint32_t t2 = s0 + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            memmove(v + 1, v, 7 * sizeof(uint32_t));
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; i++) {
            h[i] += v[i];
        }
    }

    char text[65];
    for (int i = 0; i < 8; i++) {
        snprintf(text + i * 8, 9, "%08x", static_cast<unsigned>(h[i]));
    }
    return text;
}

bool isReleaseFile(const std::string &data, const Release &release) {
    return data.size() == release.size && data.compare(0, 4, "\x7f" "ELF") == 0 && sha256(data) == release.sha256;
}

std::string findPluginFile(const std::string &folder) {
    DIR *dir = opendir(folder.c_str());
    if (!dir) {
        return "";
    }
    std::string found;
    int count = 0;
    while (const dirent *entry = readdir(dir)) {
        // A browser can make "ProtaRPC (1).wps" of it.
        const std::string name = entry->d_name;
        if (name.size() >= 12 && strncasecmp(name.c_str(), "ProtaRPC", 8) == 0 && strcasecmp(name.c_str() + name.size() - 4, ".wps") == 0) {
            found = folder + "/" + name;
            count++;
        }
    }
    closedir(dir);
    return count == 1 ? found : "";
}

bool writeNewFile(const std::string &pluginPath, const std::string &data) {
    const std::string path = pluginPath + NEW_ENDING;

    FILE *file = fopen(path.c_str(), "wb");
    if (!file) {
        return false;
    }
    bool ok = fwrite(data.data(), 1, data.size(), file) == data.size();
    ok      = fflush(file) == 0 && ok;
    ok      = fsync(fileno(file)) == 0 && ok;
    ok      = fclose(file) == 0 && ok;

    std::string written;
    if (ok && readWholeFile(path, written) && written == data) {
        return true;
    }
    remove(path.c_str());
    return false;
}

bool swapInNewFile(const std::string &pluginPath) {
    const std::string newPath = pluginPath + NEW_ENDING;
    const std::string oldPath = pluginPath + OLD_ENDING;

    // Left behind if the console was turned off at the wrong moment.
    remove(oldPath.c_str());
    if (rename(pluginPath.c_str(), oldPath.c_str()) != 0) {
        remove(newPath.c_str());
        return false;
    }
    if (rename(newPath.c_str(), pluginPath.c_str()) != 0) {
        rename(oldPath.c_str(), pluginPath.c_str());
        remove(newPath.c_str());
        return false;
    }
    remove(oldPath.c_str());
    return true;
}
