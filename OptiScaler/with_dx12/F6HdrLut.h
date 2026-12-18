// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <charconv>
#include <cmath>
#include <istream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace f6hdr
{
struct Lut
{
    unsigned size = 0;
    // .cube rows are already in Texture3D upload order, red varying fastest.
    std::vector<std::array<float, 4>> data;
};

inline bool ReadCube(std::istream& input, Lut& output)
{
    output = {};
    Lut lut;
    unsigned count = 0;
    bool title = false, domainMin = false, domainMax = false;
    std::string line;
    bool firstLine = true;
    while (std::getline(input, line))
    {
        std::string_view rest(line);
        if (firstLine && rest.starts_with("\xEF\xBB\xBF")) rest.remove_prefix(3);
        firstLine = false;
        auto next = [&]() {
            const auto start = rest.find_first_not_of(" \t\r");
            if (start == rest.npos || rest[start] == '#') return std::string_view{};
            rest.remove_prefix(start);
            const auto token = rest.substr(0, rest.find_first_of(" \t\r#"));
            rest.remove_prefix(token.size());
            return token;
        };

        auto token = next();
        if (token.empty()) continue;
        if (token == "TITLE")
        {
            // A quoted title may itself contain a comment marker.
            const auto start = rest.find_first_not_of(" \t");
            if (title || !lut.data.empty() || start == rest.npos || rest[start] != '"') return false;
            const auto end = rest.find('"', start + 1);
            if (end == rest.npos) return false;
            rest.remove_prefix(end + 1);
            if (!next().empty()) return false;
            title = true;
            continue;
        }
        if (token == "LUT_3D_SIZE")
        {
            token = next();
            if (lut.size || token.empty() || !next().empty()) return false;
            const auto end = token.data() + token.size();
            const auto result = std::from_chars(token.data(), end, lut.size);
            if (result.ec != std::errc{} || result.ptr != end || lut.size < 2 || lut.size > 65) return false;
            count = lut.size * lut.size * lut.size;
            lut.data.reserve(count);
            continue;
        }

        const bool domain = token == "DOMAIN_MIN" || token == "DOMAIN_MAX";
        const bool upper = token == "DOMAIN_MAX";
        if (domain)
        {
            bool& seen = upper ? domainMax : domainMin;
            if (seen || !lut.data.empty()) return false;
            seen = true;
        }
        else if (lut.data.size() >= count) return false;

        std::array<float, 4> texel{0, 0, 0, 1};
        for (unsigned c = 0; c < 3; ++c)
        {
            if (domain || c != 0) token = next();
            if (token.starts_with('+') && !token.starts_with("+-")) token.remove_prefix(1);
            if (token.empty()) return false;
            const auto end = token.data() + token.size();
            const auto result = std::from_chars(token.data(), end, texel[c]);
            if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(texel[c])) return false;
            if (domain && texel[c] != (upper ? 1.0f : 0.0f)) return false;
        }
        if (!next().empty()) return false;
        if (!domain) lut.data.push_back(texel);
    }
    if (input.bad() || !input.eof() || !count || lut.data.size() != count) return false;
    output = std::move(lut);
    return true;
}
} // namespace f6hdr
