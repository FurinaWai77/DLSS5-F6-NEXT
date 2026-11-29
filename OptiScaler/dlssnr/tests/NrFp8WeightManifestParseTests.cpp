#include <dlssnr/NrFp8WeightManifest.h>

#include <cstdio>

using namespace DlssNr::Fp8;

namespace
{
void Check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool Rejects(std::string_view text)
{
    std::istringstream input { std::string(text) };
    try
    {
        ParseWeightManifest(input, 1024);
        return false;
    }
    catch (const std::runtime_error&)
    {
        return true;
    }
}
}

int main()
{
    try
    {
        std::istringstream input(
            "# FP8 fixture\r\n\r\nevaluation 4\r\n"
            "launch 1 name sw1 params 32 record 8 params 48 record 24 offset 0 bytes 127\r\n"
            "launch 3 name out params 32 record 8 offset 512 bytes 512 blend 16");
        const auto manifest = ParseWeightManifest(input, 1024);
        Check(manifest.launches.size() == 4 && manifest.weightedCount == 2 && manifest.binaryBytes == 1024,
              "keep evaluation and weight counts separate");
        Check(!manifest.launches[0] && !manifest.launches[2], "clear and unweighted ordinals stay unweighted");
        Check(manifest.launches[1] && manifest.launches[3], "weighted ordinals must be present");
        const auto& first = *manifest.launches[1];
        const auto& output = *manifest.launches[3];
        const auto firstLayout = MatchWeightedLaunch(first, "sw1", 32);
        const auto secondLayout = MatchWeightedLaunch(first, "sw1", 48);
        const auto blend = MatchWeightedLaunch(output, "out_simple_blend_full_rect", 160);
        Check(firstLayout && firstLayout->recordPointerOffset == 8 && firstLayout->recordOffset == 0 &&
                  firstLayout->blendPointerOffset == 0, "match first layout including binary offset zero");
        Check(secondLayout && secondLayout->recordPointerOffset == 24, "match the exact alternate size");
        Check(blend && blend->blendPointerOffset == 16 && blend->recordPointerOffset == 8 && blend->recordOffset == 512,
              "match the documented output blend ABI");
        Check(output.recordBytes == 512 && MatchWeightedLaunch(output, "out", 32).has_value(),
              "allow a record ending exactly at EOF and the base output ABI");
        Check(!MatchWeightedLaunch(first, "other", 32) && !MatchWeightedLaunch(first, "sw1", 33) &&
                  !MatchWeightedLaunch(first, "sw1_simple_blend_full_rect", 160) &&
                  !MatchWeightedLaunch(output, "out_simple_blend_full_rect", 32) &&
                  !MatchWeightedLaunch(output, "out", 160), "do not substitute names or parameter layouts");
        Check(WholeEvaluation(manifest, 4, 2, false) && WholeEvaluation(manifest, 5, 2, false) &&
                  !WholeEvaluation(manifest, 0, 0, false) && !WholeEvaluation(manifest, 3, 2, false) &&
                  !WholeEvaluation(manifest, 4, 1, false) && !WholeEvaluation(manifest, 4, 2, true),
              "refuse incomplete or failed evaluations; allow post-network launches");
        constexpr std::string_view invalid[] = {
            "evaluation 4\n", "evaluation 4097\n", "evaluation 4x\n", "evaluation 4 extra\n",
            "evaluation 4\nevaluation 4\n", "launch 1 name first params 32 record 8 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 0 name first params 32 record 8 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 4 name first params 32 record 8 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 bytes 1\n"
            "launch 1 name first params 32 record 8 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first name second params 32 record 8 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 params 32 record 16 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 513 record 8 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 4294967295 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 0 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 25 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 params 48 offset 0 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 bytes 1 blend 4294967295\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 bytes 1 blend 12\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 offset 512 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 1 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 1024 bytes 1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 512 bytes 18446744073709551615\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 bytes -1\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 bytes 0\n",
            "evaluation 4\nlaunch 1 name first params 32 record 8 offset 0 bytes 1 extra\n",
        };
        for (const auto text : invalid)
            if (!Rejects(text))
                throw std::runtime_error("accepted invalid fixture: " + std::string(text));

        std::istringstream largeBlend("evaluation 2\nlaunch 1 name out params 392 record 8 offset 0 bytes 1 blend 16");
        const auto largeManifest = ParseWeightManifest(largeBlend, 1024);
        Check(!MatchWeightedLaunch(*largeManifest.launches[1], "out_simple_blend_full_rect", 520),
              "the blend variant must also fit the actual launch buffer");
        std::puts("PASS FP8 manifest grammar, bounds, exact ABI, and complete-evaluation gate");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL FP8 manifest parser: %s\n", error.what());
        return 1;
    }
}
