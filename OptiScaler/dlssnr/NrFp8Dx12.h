#pragma once

#include <filesystem>
#include <string>
#include <shaders/dlssnr/DlssNr_RecordingLifetime.h>

namespace DlssNr::Fp8
{
void* WrapNvapi(unsigned id, void* original);
bool BeginDx12(unsigned preset, const std::filesystem::path& root, ID3D12GraphicsCommandList* commands,
              const DlssNrGpuLifetime::Use& recording);
bool EndDx12(unsigned preset, const DlssNrGpuLifetime::Use& recording, bool evaluated);
void ReleaseDx12(ID3D12Device* device);
void RefuseDx12(unsigned preset, const char* reason);
std::string StatusDx12(unsigned preset);
}
