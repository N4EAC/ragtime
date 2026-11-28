#include "ragtime/plugin/Base64.h"

#include <cstddef>
#include <utility>

namespace ragtime::plugin
{

namespace
{

const char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int valueOf(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

} // namespace

std::string base64Encode(const std::vector<uint8_t>& bytes)
{
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 3 <= bytes.size(); i += 3)
    {
        uint32_t n = ((uint32_t)bytes[i] << 16) | ((uint32_t)bytes[i + 1] << 8) | bytes[i + 2];
        out += ALPHABET[(n >> 18) & 63];
        out += ALPHABET[(n >> 12) & 63];
        out += ALPHABET[(n >> 6) & 63];
        out += ALPHABET[n & 63];
    }
    size_t left = bytes.size() - i;
    if (left == 1)
    {
        uint32_t n = (uint32_t)bytes[i] << 16;
        out += ALPHABET[(n >> 18) & 63];
        out += ALPHABET[(n >> 12) & 63];
        out += "==";
    }
    else if (left == 2)
    {
        uint32_t n = ((uint32_t)bytes[i] << 16) | ((uint32_t)bytes[i + 1] << 8);
        out += ALPHABET[(n >> 18) & 63];
        out += ALPHABET[(n >> 12) & 63];
        out += ALPHABET[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

bool base64Decode(const std::string& text, std::vector<uint8_t>& out)
{
    if (text.size() % 4 != 0) return false;
    std::vector<uint8_t> bytes;
    bytes.reserve(text.size() / 4 * 3);
    for (size_t i = 0; i < text.size(); i += 4)
    {
        bool last = i + 4 == text.size();
        int v[4];
        int pad = 0;
        for (int k = 0; k < 4; k++)
        {
            char c = text[i + k];
            if (c == '=')
            {
                // Only in the last group, as its last one or two.
                if (!last || k < 2) return false;
                pad++;
                v[k] = 0;
                continue;
            }
            if (pad > 0) return false;  // a letter after =
            v[k] = valueOf(c);
            if (v[k] < 0) return false;
        }
        uint32_t n = ((uint32_t)v[0] << 18) | ((uint32_t)v[1] << 12) | ((uint32_t)v[2] << 6) | (uint32_t)v[3];
        bytes.push_back((uint8_t)(n >> 16));
        if (pad < 2) bytes.push_back((uint8_t)(n >> 8));
        if (pad < 1) bytes.push_back((uint8_t)n);
    }
    out = std::move(bytes);
    return true;
}

} // namespace ragtime::plugin
