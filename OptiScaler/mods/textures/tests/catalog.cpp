#include <mods/textures/MiTextureCatalog.h>
#include <mods/MiCrc32c.h>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;
using mi::textures::LoadCatalog;
void Require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Require(argc == 4, "Expected Mini, Core increment and fixture directories");
        const auto mini = fs::canonical(argv[1]), core = fs::canonical(argv[2]), fixture = fs::canonical(argv[3]);
        const auto first = LoadCatalog({mini});
        const auto second = LoadCatalog({core});
        Require(first.matches.size() == 373 && !first.missing, "Original Mini import failed");
        Require(second.matches.size() == 211 && !second.missing, "Core increment import failed");
        const auto miniFirst = LoadCatalog({mini, core});
        const auto coreFirst = LoadCatalog({core, mini});
        constexpr std::uint32_t overlap = 0xe5d256af;
        Require(miniFirst.matches.size() == 546 && miniFirst.shadowed == 38 && coreFirst.shadowed == 38, "Different overlap count");
        Require(miniFirst.assets.at(miniFirst.Find(overlap)).path.extension() == L".png" &&
                coreFirst.assets.at(coreFirst.Find(overlap)).path.extension() == L".dds", "List order did not decide equal priorities");
        auto missing = fixture / L"missing.ini";
        std::ofstream(missing) << "[TextureOverrideX]\nhash=e5d256af\nthis=ResourceX\n[ResourceX]\nfilename=not-present.dds\n";
        const auto withMissing = LoadCatalog({missing, core});
        Require(withMissing.missing == 1 && withMissing.Find(overlap) != mi::textures::InvalidAsset, "Missing higher rule masked an existing file");
        auto mixed = fixture / L"mixed.ini";
        std::ofstream(mixed) << "[Present]\nrun=CommandListInfo\n[CommandListInfo]\ndrawindexed=auto\n"
            "[TextureOverrideX]\nhash=aaaaaaaa\nthis=ResourceX\n[ResourceX]\nfilename=not-present.dds\n";
        bool rejected = false;
        try { (void)LoadCatalog({mixed}); }
        catch (const std::runtime_error&) { rejected = true; }
        Require(rejected, "Mixed package admitted as a static texture list");
        constexpr char crcInput[] = "123456789";
        const auto leading = gimi::ResourceCrc32c(0, crcInput, 3);
        Require(gimi::ResourceCrc32c(0, crcInput, 9) == 0xe3069283u &&
                gimi::ResourceCrc32c(leading, crcInput + 3, 6) == 0xe3069283u, "CRC32C single and segmented bit parity");
        std::puts("PASS: 373 original PNG mappings, 211 Core DDS mappings, 38 overlaps, both orders, missing fallback, mixed refusal, CRC32C parity");
        return 0;
    }
    catch (const std::exception& error) { std::fputs(error.what(), stderr); return 1; }
}
