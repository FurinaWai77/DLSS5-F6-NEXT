// Run against the extracted, SHA256-verified standard v0.9.0 asset directory.
// Uses all three production loaders. No GPU or NGX runtime is needed here.
#include <dlssnr/nvfp4/NrAssetLayout.h>
#include <dlssnr/nvfp4/NrFfnV2.h>
#include <dlssnr/nvfp4/NrSwin4.h>
#include <dlssnr/nvfp4/NrNet4.h>
#include <cstdio>
#include <stdexcept>

void Check(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Check(argc == 2, "provide the pinned standard release's NVFP4 asset directory");
        const std::filesystem::path assets(argv[1]);
        NrFfnV2::Options ffn;
        ffn.assets = assets; ffn.modelFolders = ffn.trained = true;
        NrFfnV2::Enable(ffn);
        NrSwin4::Options swin;
        swin.assets = assets / L"swin4"; swin.widths = 12; swin.set = 1;
        NrSwin4::Enable(swin);
        NrNet4::Options net;
        net.assets = assets; net.family[NrNet4::Split].groups = 63; net.family[NrNet4::Vit].groups = 7;
        net.family[NrNet4::Split].trained = net.family[NrNet4::Vit].trained = true;
        NrNet4::Enable(net);
        Check(NrNet4::Snapshot().configured, "every requested family manifest must load");
        for (unsigned set : {1u, 12u, 13u})
        {
            Check(NrFfnV2::HasSet(set), "missing FFN records");
            Check(NrSwin4::HasSet(set), "missing Swin records or sidecars");
            Check(NrNet4::HasSet(set), "missing split/ViT records or set manifest");
            Check(NrSwin4::UseSet(set) == set, "requested set must stay selected");
        }
        Check(!NrFfnV2::HasSet(2) && !NrSwin4::HasSet(2) && !NrNet4::HasSet(2), "removed set cannot be available");
        Check(NrSwin4::UseSet(2) == 1, "missing set exposes the actual upstream default, so the host can reject it");
        for (const char* family : {"split4", "vit4", "swin4"})
            Check(DlssNr::Nvfp4::LayoutWeights(assets / family, family).filename() == std::string(family) + "_trained.bin",
                  "trained-only package must supply the base manifest layout");
        Check(DlssNr::Nvfp4::LayoutWeights(assets / L"modelA", "ffn_v2").filename() == L"ffn_v2_trained.bin",
              "trained-only FFN layout must load");
        std::puts("PASS actual v0.9.0 trained-only assets: all production manifests, sets 1/12/13, removed-set rejection");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL NVFP4 assets: %s\n", error.what());
        return 1;
    }
}
