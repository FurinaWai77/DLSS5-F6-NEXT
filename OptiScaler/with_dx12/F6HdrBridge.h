// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "F6HdrPass.h"
#include "F6HdrOutput.h"
#include <ui_mask/DrawUiMask.h>
#include <array>
#include <memory>

namespace f6hdr
{
// Scoped to a single DX11-w-DX12 bridge. No global "HDR active" switch.
struct Bridge final
{
    Settings settings;
    Pass pass;
    std::array<DrawUiMask::FramePtr, 16> masks {};
    bool pq = false;
    ULONGLONG nextCheck = 0;

    static std::unique_ptr<Bridge> Prepare(ID3D12Device* device, DXGI_FORMAT& format, DXGI_USAGE& usage);
    void Refresh(IDXGISwapChain3* chain, bool force);
    DXGI_FORMAT ResizeFormat(DXGI_FORMAT source) const
    {
        return SdrInput(source) || source == DXGI_FORMAT_UNKNOWN ? Output : source;
    }
};
}
