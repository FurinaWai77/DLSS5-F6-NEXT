// SPDX-License-Identifier: GPL-3.0-or-later
#include "../F6HdrLut.h"
#include <cstdio>
#include <sstream>
#include <stdexcept>

namespace
{
unsigned checks = 0;
void Check(bool ok, const char* reason)
{
    ++checks;
    if (!ok) throw std::runtime_error(reason);
}
}

int main()
try
{
    const std::string size = "LUT_3D_SIZE 2\n";
    const std::string rows = "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1";
    f6hdr::Lut lut;
    auto parse = [&](const std::string& text) {
        std::istringstream input(text);
        return f6hdr::ReadCube(input, lut);
    };
    Check(parse(size + rows), "default domain, unterminated final line");
    Check(lut.size == 2 && lut.data.size() == 8, "2x2x2 lattice");
    Check(lut.data[1] == std::array<float, 4>{1, 0, 0, 1} &&
          lut.data[2] == std::array<float, 4>{0, 1, 0, 1} &&
          lut.data[4] == std::array<float, 4>{0, 0, 1, 1}, "RGB order and alpha");
    Check(parse("\xef\xbb\xbf# file\r\n\tTITLE \"Study #2\" # note\r\n\nDOMAIN_MIN 0 0 0\r\n"
                "LUT_3D_SIZE\t2 # small\r\nDOMAIN_MAX 1 1.0 1e0\r\n"
                "-.5\t+1.25 5e-1 # overrange\r\n" + rows.substr(6)), "comments, BOM and explicit domain");
    Check(lut.data[0] == std::array<float, 4>{-.5f, 1.25f, .5f, 1}, "preserve finite output range");

    auto reject = [&](const std::string& text) {
        lut = {1, {{1, 1, 1, 1}}};
        Check(!parse(text) && !lut.size && lut.data.empty(), "malformed input must leave an empty LUT");
    };
    reject("");
    reject("# no data\n");
    reject(rows);
    reject(size + rows.substr(6));
    reject(size + rows + "\n1 0 0");
    reject(size + size + rows);
    for (auto line : {"TITLE \"unclosed", "DOMAIN_MIN -1 0 0", "DOMAIN_MAX 1 .5 1",
                      "DOMAIN_MAX 1 1 1 1", "DOMAIN_MIN 0 0 0\nDOMAIN_MIN 0 0 0", "LUT_1D_SIZE 2"})
        reject(std::string(line) + "\n" + size + rows);
    for (auto n : {"1", "66", "-2", "2.0", "2 3", "4294967298"})
        reject(std::string("LUT_3D_SIZE ") + n + "\n" + rows);
    for (auto row : {"1 1", "1 1 1 1", "1 1 1bad", "nan 0 0", "1 -inf 0", "1 1 1e99", "+-1 1 1"})
        reject(size + rows.substr(0, rows.size() - 5) + row);
    reject(size + rows + "\nDOMAIN_MIN 0 0 0");

    std::string large = "LUT_3D_SIZE 65\n";
    for (unsigned i = 0; i < 274625; ++i) large += "0 0 0\n";
    Check(parse(large) && lut.size == 65 && lut.data.size() == 274625, "accept maximum supported grid");
    large.replace(large.find("65"), 2, "66");
    for (unsigned i = 274625; i < 287496; ++i) large += "0 0 0\n";
    reject(large);
    std::printf("PASS F6 HDR .cube: %u checks\n", checks);
    return 0;
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "FAIL check %u: %s\n", checks, e.what());
    return 1;
}
