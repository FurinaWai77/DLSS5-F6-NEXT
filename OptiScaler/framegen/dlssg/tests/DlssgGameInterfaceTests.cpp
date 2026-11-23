// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#include <Windows.h>
#include "../DlssgGameInterface.h"
#include <cstdio>
#include <initializer_list>
#include <stdexcept>

namespace
{
unsigned checks = 0, aCalls = 0, bCalls = 0;
void Check(bool value, const char* label)
{
    ++checks;
    if (!value) throw std::runtime_error(label);
}
sl::Result SetA(const sl::ViewportHandle&, const sl::DLSSGOptions&) { return sl::Result::eOk; }
sl::Result SetB(const sl::ViewportHandle&, const sl::DLSSGOptions&) { return sl::Result::eOk; }
sl::Result GetA(const sl::ViewportHandle&, sl::DLSSGState&, const sl::DLSSGOptions*) { return sl::Result::eOk; }
sl::Result GetB(const sl::ViewportHandle&, sl::DLSSGState&, const sl::DLSSGOptions*) { return sl::Result::eOk; }
using Resolver = void* (*)(const char*);
void* ResolveB(const char* name)
{
    ++bCalls;
    return std::strcmp(name, "slDLSSGSetOptions") == 0 ? reinterpret_cast<void*>(&SetB) : reinterpret_cast<void*>(&GetB);
}
Resolver current = ResolveB;
void* ResolveA(const char* name)
{
    ++aCalls;
    current = ResolveB;
    return std::strcmp(name, "slDLSSGSetOptions") == 0 ? reinterpret_cast<void*>(&SetA) : reinterpret_cast<void*>(&GetA);
}
void Options()
{
    SYSTEM_INFO info {};
    GetSystemInfo(&info);
    auto* allocation = static_cast<unsigned char*>(VirtualAlloc(nullptr, 2 * info.dwPageSize,
        MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Check(allocation != nullptr, "allocate ABI guard pages");
    DWORD previous = 0;
    Check(VirtualProtect(allocation + info.dwPageSize, info.dwPageSize, PAGE_NOACCESS, &previous) != FALSE,
        "protect tail after old ABI object");
    for (uint32_t version : {1u, 2u, 3u, 4u, 5u, 99u})
    {
        sl::DLSSGOptions full {};
        full.structVersion = version;
        full.mode = sl::DLSSGMode::eOn;
        full.numFramesToGenerate = 3;
        full.colorWidth = 2560;
        full.colorHeight = 1600;
        full.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
        const size_t size = version == 1 ? 104 : version <= 3 ? 112 : sizeof(full);
        auto* placed = allocation + info.dwPageSize - size;
        std::memcpy(placed, &full, size);
        const auto& old = *reinterpret_cast<const sl::DLSSGOptions*>(placed);
        auto copy = dlssg::game::CopyOptions(old);
        auto cached = copy;
        Check(cached.structVersion == sl::kStructVersion5, "cache is a complete current schema");
        Check(cached.mode == full.mode && cached.numFramesToGenerate == 3 && cached.flags == full.flags,
            "old game options payload preserved");
        Check(cached.colorWidth == 2560 && cached.colorHeight == 1600, "old size fields preserved");
        if (version == 1)
        {
            Check(cached.bReserved15 == sl::eInvalid, "v1 absent tail retains SDK defaults");
            Check(cached.enableUserInterfaceRecomposition == sl::eFalse && cached.dynamicTargetFrameRate == 0,
                "v1 does not read unavailable fields");
        }
        copy.numFramesToGenerate = 1;
        Check(cached.numFramesToGenerate == 3, "saved game options precede product overrides");
    }
    Check(VirtualFree(allocation, 0, MEM_RELEASE) != FALSE, "release ABI pages");
}
}
int main()
{
    try
    {
        Options();
        current = ResolveA;
        auto pair = dlssg::game::Resolve(current);
        Check(pair.setOptions == &SetA && pair.getState == &GetA && aCalls == 2 && bCalls == 0,
            "resolver switch during first lookup cannot mix plugins");
        pair = dlssg::game::Resolve(current);
        Check(pair.setOptions == &SetB && pair.getState == &GetB && bCalls == 2,
            "replacement plugin supplies both entries");
        pair = dlssg::game::Resolve([](const char* name) -> void* {
            return std::strcmp(name, "slDLSSGSetOptions") == 0 ? reinterpret_cast<void*>(&SetB) : nullptr;
        });
        Check(pair.setOptions == &SetB && !pair.getState, "missing new entry never retains superseded GetState");
    }
    catch (const std::exception& error) { std::fprintf(stderr, "FAILED: %s\n", error.what()); return 1; }
    std::printf("DlssgGameInterface: %u checks passed\n", checks);
}
