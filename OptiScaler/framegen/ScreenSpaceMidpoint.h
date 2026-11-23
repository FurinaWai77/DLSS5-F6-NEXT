// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <d3d12.h>
#include <wrl/client.h>

namespace framegen
{
// Depth-free midpoint for two finished pictures with the same color encoding.
// The owner records on its DIRECT list and retires the list, textures and this
// descriptor heap on that queue before calling Record again or destroying it.
class ScreenSpaceMidpoint final
{
public:
    // Both sources are in NON_PIXEL_SHADER_RESOURCE, output in UNORDERED_ACCESS.
    // Flow is OpticalFlowDx12's current-to-previous offset; cut is its 2x1 flag.
    bool Init(ID3D12Device* device);
    bool Record(ID3D12GraphicsCommandList* list, ID3D12Resource* current,
                ID3D12Resource* previous, ID3D12Resource* flow, ID3D12Resource* cut,
                ID3D12Resource* output) const;

private:
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
};
}
