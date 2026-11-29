#include <dlssnr/NrFp8WeightManifest.h>
#include <dlssnr/NrModelSelection.h>

#include <array>
#include <cstdio>

namespace fs = std::filesystem;
namespace Fp8 = DlssNr::Fp8;
namespace Nvfp4 = DlssNr::Nvfp4;

static_assert(Fp8::WeightSet(23) == 5u && Fp8::WeightSet(24) == 6u && Fp8::ModelACarrierPreset == 1u);
static_assert(!Fp8::WeightSet(1) && !Fp8::WeightSet(17) && !Fp8::WeightSet(18) && !Fp8::WeightSet(19) &&
              !Fp8::WeightSet(20) && !Fp8::WeightSet(21) && !Fp8::WeightSet(22) && !Fp8::WeightSet(25));
static_assert(Nvfp4::IsKnown(4) && Nvfp4::RuntimePreset(4) == 1 && Nvfp4::WeightSet(15) == 12 &&
              Nvfp4::WeightSet(16) == 13 && !Fp8::WeightSet(4) && !Fp8::WeightSet(15) && !Fp8::WeightSet(16));

namespace
{
void Check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void WriteFile(const fs::path& path, std::string_view bytes)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("could not write synthetic fixture");
}

bool Refused(const fs::path& root, unsigned preset, std::string_view expected)
{
    try
    {
        Fp8::LoadWeightManifest(root, preset);
        return false;
    }
    catch (const std::runtime_error& error)
    {
        return std::string_view(error.what()).find(expected) != std::string_view::npos;
    }
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        if (argc == 3 && std::wstring_view(argv[1]) == L"--check-existing")
        {
            for (const unsigned preset : {23u, 24u})
            {
                const auto manifest = Fp8::LoadWeightManifest(argv[2], preset);
                std::printf("preset %u, set %u: %zu launch ordinals, %u weight records, %llu bytes\n", preset,
                            manifest.set, manifest.launches.size(), manifest.weightedCount,
                            static_cast<unsigned long long>(manifest.binaryBytes));
            }
            return 0;
        }

        Check(argc == 2, "provide a fresh task-specific temporary directory (or --check-existing <nvfp4 root>)");
        const fs::path root(argv[1]);
        Check(fs::is_directory(root) && fs::is_empty(root), "synthetic fixture root must be an empty directory");
        const auto folder = root / "fp8";
        Check(fs::create_directory(folder), "could not create fixture subdirectory");
        const std::array<char, 1024> blob {};
        constexpr std::string_view first = "evaluation 2\nlaunch 1 name first params 32 record 8 offset 0 bytes 16\n";
        constexpr std::string_view second = "evaluation 2\nlaunch 1 name second params 32 record 8 offset 512 bytes 32\n";
        const auto binary5 = folder / "fp8_set5.bin";
        const auto binary6 = folder / "fp8_set6.bin";
        const auto manifest5 = folder / "fp8_set5.txt";
        const auto manifest6 = folder / "fp8_set6.txt";
        WriteFile(binary5, { blob.data(), blob.size() });
        WriteFile(manifest5, first);
        WriteFile(folder / "fp8_set1.bin", { blob.data(), blob.size() });
        WriteFile(folder / "fp8_set1.txt", first);

        const auto set5 = Fp8::LoadWeightManifest(root, 23);
        Check(set5.set == 5 && set5.binary == binary5 && set5.launches[1] && set5.launches[1]->name == "first",
              "preset 23 must select set 5 exactly");
        Check(Refused(root, 24, "fp8_set6.bin"), "set 5 must not replace a missing set 6 binary");
        Check(Refused(root, 17, "unsupported FP8 weight preset 17"), "ignore even a present historical set");
        Check(Refused(root, 1, "unsupported FP8 weight preset 1"), "do not reinterpret Model A as FP8 custom weights");
        Check(Refused(root, 16, "unsupported FP8 weight preset 16"), "leave NVFP4's preset alone");

        WriteFile(binary6, { blob.data(), blob.size() });
        Check(Refused(root, 24, "fp8_set6.txt"), "set 5 must not replace a missing set 6 manifest");
        WriteFile(manifest6, second);
        const auto set6 = Fp8::LoadWeightManifest(root, 24);
        Check(set6.set == 6 && set6.binary == binary6 && set6.launches[1] && set6.launches[1]->name == "second",
              "preset 24 must select set 6 exactly");
        Check(!Fp8::MatchWeightedLaunch(*set6.launches[1], "first", 32), "set 6 must not use set 5's launch layout");
        WriteFile(binary6, { blob.data(), 512 });
        Check(Refused(root, 24, "fp8_set6.txt: line 2"), "truncated requested set must be rejected");
        Check(Fp8::LoadWeightManifest(root, 23).set == 5, "a bad set 6 must not poison an intact set 5");

        WriteFile(binary6, { blob.data(), blob.size() });
        WriteFile(manifest5, "evaluation 2\n");
        Check(Refused(root, 23, "fp8_set5.txt"), "do not fall forward to set 6 on a bad set 5 manifest");
        Check(Fp8::LoadWeightManifest(root, 24).set == 6, "a bad set 5 must not poison an intact set 6");
        std::puts("PASS exact FP8 set selection and missing, truncated, malformed, legacy, and NVFP4 negative controls");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL FP8 no-fallback selection: %s\n", error.what());
        return 1;
    }
}
