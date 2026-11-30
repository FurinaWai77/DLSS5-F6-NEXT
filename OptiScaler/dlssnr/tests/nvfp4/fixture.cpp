// Production selection/orchestration with deterministic kernel-layer doubles.
// Actual NVIDIA execution is tested separately through the built F6 DLL.
#include <dlssnr/PassProfiles.h>
#include <dlssnr/NrNvfp4.h>
#include <dlssnr/nvfp4/NrFfnV2.h>
#include <dlssnr/nvfp4/NrNet4.h>
#include <dlssnr/nvfp4/NrSwin4.h>
#include <cstdio>
#include <stdexcept>

namespace Test
{
unsigned checks = 0, sw = 0, net = 0, ffn = 0, released = 0, set = 0;
unsigned missingLayer = 0;
uint64_t swinFailures = 0, ffnFailures = 0;
NrNet4::ExecutionSnapshot network = { {}, {}, 0, true };
bool loadFailure = false, failedPair = false, paused = true;
void Check(bool value, const char* message)
{
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); throw std::runtime_error(message); }
}
void Work(bool complete = true)
{
    ++sw;
    if (complete) { ++net; ++ffn; ++network.replaced[NrNet4::Split]; ++network.replaced[NrNet4::Vit]; }
}
}
namespace NrFfnV2
{
void SetLog(void (*)(const char*)) {}
void* WrapNvapi(unsigned, void* original) { return original; }
void Enable(const Options& options) { Test::Check(options.modelFolders && options.trained && options.minTokens == 0, "FFN uses the full NVFP4 model"); }
void Pause(bool value) { Test::paused = value; }
void UseSet(unsigned value) { Test::Check(value == Test::set, "FFN and Swin use the same weights"); }
void EndEvaluation(ID3D12GraphicsCommandList*) noexcept {}
void ReleaseDevice(ID3D12Device*) { ++Test::released; }
bool Failed() { return Test::failedPair; }
ExecutionSnapshot Snapshot() { return {Test::ffn, Test::ffnFailures, Test::failedPair}; }
bool HasSet(unsigned) { return Test::missingLayer != 3; }
std::string Status(bool) { return "feed-forward pairs replaced: " + std::to_string(Test::ffn); }
}
namespace NrSwin4
{
void SetLog(void (*)(const char*)) {}
void* WrapNvapi(unsigned, void* original) { return original; }
void Enable(const Options& options) { Test::Check(options.widths == 12 && options.set == 1, "Swin uses the trained 128/256 layers"); if (Test::loadFailure) throw std::runtime_error("missing assets"); }
void Disable() {}
void Pause(bool) {}
unsigned UseSet(unsigned value) { Test::set = Test::missingLayer == 1 ? 1u : value; return Test::set; }
ExecutionSnapshot Snapshot() { return {Test::sw, Test::swinFailures, true}; }
bool HasSet(unsigned) { return Test::missingLayer != 1; }
void EndEvaluation(ID3D12GraphicsCommandList*) noexcept {}
void ReleaseDevice(ID3D12Device*) { ++Test::released; }
std::string Status(bool counters) { return counters ? "active | blocks replaced: E128: " + std::to_string(Test::sw) + ", left to the runtime: 400" : "active"; }
}
namespace NrNet4
{
void SetLog(void (*)(const char*)) {}
void* WrapNvapi(unsigned, void* original) { return original; }
void Enable(const Options& options) { Test::Check(options.family[Split].groups == 63 && options.family[Vit].groups == 7, "all selected network groups enabled"); }
void Disable() {}
void Pause(bool) {}
void UseSet(unsigned value) { Test::Check(value == Test::set, "network and Swin use the same weights"); }
void EndEvaluation(ID3D12GraphicsCommandList*) noexcept {}
void ReleaseDevice(ID3D12Device*) { ++Test::released; }
ExecutionSnapshot Snapshot() { return Test::network; }
bool HasSet(unsigned) { return Test::missingLayer != 2; }
std::string Status(bool) { return "split replaced " + std::to_string(Test::net); }
}
int main()
{
    using namespace DlssNr;
    using Test::Check;
    try
    {
        Config cfg;
        cfg.DlssNrAutoMask = true;
        cfg.DlssNrPass2AutoMask = true;
        cfg.DlssNrPass3AutoMask = true;
        cfg.DlssNrSkinStructure = 12.0f;
        cfg.DlssNrExtraPasses[0].autoMask = true;
        for (unsigned pass = 0; pass < MaxPassCount; ++pass)
        {
            const auto tuning = Profiles::PassTuning(cfg, pass);
            Check(!tuning.autoMask && tuning.skin == 1.0f, "legacy settings cannot re-enable automatic skin masking");
        }
        for (unsigned model : Models::ModelValues)
        {
            if (Fp8::WeightSet(model)) continue;
            cfg.DlssNrPreset = model;
            Check(Profiles::PassPreset(cfg, 0) == model && Profiles::PassPreset(cfg, 1) == model, "requested model and inheritance preserve exact IDs");
            Check(Nvfp4::RuntimePreset(model) == (Nvfp4::IsNvfp4(model) ? 1u : model), "only the NGX preset maps to Model A");
        }
        cfg.DlssNrPreset = 1u;
        cfg.DlssNrPass2Preset = 16u;
        cfg.DlssNrPass3Preset = 15u;
        cfg.DlssNrExtraPasses[0].preset = 4u;
        Check(!Profiles::WantsNvfp4(cfg, 1) && Profiles::WantsNvfp4(cfg, 2), "inactive later layers do not activate NVFP4");
        Check(Profiles::PassPreset(cfg, 2) == 15 && Profiles::PassPreset(cfg, 3) == 4, "later layers select their own NVFP4 weights");
        Check(Nvfp4::WeightSet(16) == 13 && Nvfp4::WeightSet(15) == 12 && Nvfp4::WeightSet(4) == 0, "release weight IDs are stable");
        Nvfp4::Configure(true, "test/assets");
        for (unsigned model : {4u, 16u, 15u})
        {
            Nvfp4::BeginEvaluation(model);
            Check(!Test::paused, "selected model unpauses its kernels");
            Test::Work();
            Nvfp4::EndEvaluation(nullptr);
            Check(Test::paused && Nvfp4::OursRan(true), "complete requested model is accepted and hooks return idle");
        }
        Check(Test::released == 0, "CPU Evaluate never retires GPU resources");
        Nvfp4::BeginEvaluation(4); Test::Work(false); Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "partial model is rejected");
        for (unsigned model : {4u, 16u})
            for (unsigned layer : {1u, 2u, 3u})
            {
                Test::missingLayer = layer;
                Nvfp4::BeginEvaluation(model);
                Check(Test::paused, "missing trained or fused weights keep every kernel layer paused");
                Test::Work(); Nvfp4::EndEvaluation(nullptr);
                Check(!Nvfp4::OursRan(true) && Nvfp4::Problem().find("missing") != std::string::npos,
                      "each missing weight family rejects the requested model even if other counters grow");
            }
        Test::missingLayer = 0;
        for (auto family : {NrNet4::Split, NrNet4::Vit})
        {
            Nvfp4::BeginEvaluation(4); Test::Work(); --Test::network.replaced[family]; Nvfp4::EndEvaluation(nullptr);
            Check(!Nvfp4::OursRan(true), "each requested network family must execute, independently of aggregate work");
            Nvfp4::BeginEvaluation(4); Test::Work(); ++Test::network.passed[family]; Nvfp4::EndEvaluation(nullptr);
            Check(!Nvfp4::OursRan(true), "a family that mixes replacements and runtime fallback cannot publish output");
        }
        Nvfp4::BeginEvaluation(4); Test::Work(); ++Test::network.failures; Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "a network replacement failure rejects the evaluation");
        Nvfp4::BeginEvaluation(4); Test::Work(); ++Test::swinFailures; Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "a fused-block replacement failure rejects the evaluation");
        Nvfp4::BeginEvaluation(4); Test::Work(); ++Test::ffnFailures; Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "a feed-forward replacement failure rejects the evaluation");
        Nvfp4::BeginEvaluation(4); Test::Work(); Test::network.configured = false; Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "partially loaded network manifests cannot publish output");
        Test::network.configured = true;
        Nvfp4::BeginEvaluation(5); Test::Work(); Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "removed model IDs fail visibly");
        Nvfp4::BeginEvaluation(4); Test::Work(); Test::failedPair = true; Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "half-written FFN pair cannot publish output");
        Test::failedPair = false;
        Nvfp4::Refuse("native Vulkan needs D3D12 processing");
        Check(!Nvfp4::Running() && Nvfp4::Problem().find("Vulkan") != std::string::npos, "unsupported backend reports its reason");
        Nvfp4::BeginEvaluation(1); Nvfp4::EndEvaluation(nullptr);
        Check(Nvfp4::OursRan(true) && Test::paused, "ordinary model passes through with hooks idle");
        Nvfp4::Configure(true, "test/assets");
        Nvfp4::BeginEvaluation(4); Test::Work(); Nvfp4::EndEvaluation(nullptr);
        Check(Nvfp4::OursRan(true) && Test::paused, "NVFP4 resumes after an ordinary model without reconfiguration");
        Test::loadFailure = true;
        Nvfp4::Configure(true, "test/missing-assets");
        Nvfp4::BeginEvaluation(4); Test::Work(); Nvfp4::EndEvaluation(nullptr);
        Check(!Nvfp4::OursRan(true), "failed layer initialization cannot publish an ordinary fallback");
        Nvfp4::Release(nullptr);
        Check(Test::released == 3, "explicit GPU-safe release retires all three layers");
        std::printf("NVFP4 selection/orchestration: %u checks passed\n", Test::checks);
        return 0;
    }
    catch (const std::exception&) { return 1; }
}
