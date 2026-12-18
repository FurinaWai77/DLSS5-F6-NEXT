// SPDX-License-Identifier: GPL-3.0-or-later
#include "../F6HdrSettings.h"
#include <SimpleIni.h>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

int main(int argc, char** argv)
try
{
    using namespace f6hdr;
    unsigned count = 0;
    auto check = [&](bool ok) {
        ++count;
        if (!ok) throw std::runtime_error("HDR INI contract");
    };
    CSimpleIniA ini;
    ini.SetUnicode();
    Settings s;
    auto read = [&]() { return ParseSettings([&](const char* key) {
        return ini.GetValue("F6HDR", key, nullptr);
    }, s); };
    check(read() == Request::Disabled);
    check(argc == 2 && ini.LoadFile(argv[1]) == SI_OK);
    check(read() == Request::Enabled);
    check(s.peakNits == 1000 && s.gameNits == 500 && s.uiNits == 300);
    check(s.gamma == 2.2f && s.uiGamma == 2.2f);
    check(s.strength == 1 && s.exposure == 1.10f && s.highlights == 1.10f && s.shadows == 1);
    check(s.contrast == 1 && s.contrastHigh == .9f && s.contrastLow == .9f);
    check(s.saturation == 1 && s.blowout == 0 && s.lutStrength == 1);
    auto set = [&](const char* key, const char* value) { ini.SetValue("F6HDR", key, value); };
    for (const char* token : {"-1","1e+999","NaN","infinity","nan","0","99","10001","500 nits","1000junk",""}) {
        set("ToneMapPeakNits", token);
        check(read() == Request::Invalid && s.peakNits == 1000);
    }
    set("ToneMapPeakNits", "400");
    check(read() == Request::Invalid);
    set("ToneMapGameNits", "200");
    check(read() == Request::Enabled && s.peakNits == 400 && s.gameNits == 200);
    set("ToneMapUINits","401");
    check(read() == Request::Invalid);
    set("ToneMapUINits","100");
    set("LUTStrength","0");
    check(read() == Request::Enabled && !s.lutStrength);
    set("ColorGradeSaturation","101");
    check(read() == Request::Invalid);
    set("Enabled","0");
    check(read() == Request::Disabled);
    ini.Reset();
    set("Enabled","1");
    set("ToneMapPeakNits","250");
    check(read() == Request::Enabled && s.uiNits == 250 && s.gameNits == 250);
    set("Enabled","true");
    check(read() == Request::Invalid);
    std::printf("PASS F6 HDR settings: %u checks\n", count);
    return 0;
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "FAIL %s\n", e.what());
    return 1;
}
