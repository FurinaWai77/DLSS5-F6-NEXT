// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <dxgiformat.h>

namespace f6
{
// Float color shaders expect normalized channels. This is a view selection,
// not a transfer-function conversion. Preserve explicitly typed resources.
constexpr DXGI_FORMAT ColorViewFormat(DXGI_FORMAT format) noexcept
{
    switch (format)
    {
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    default:
        return format;
    }
}
}
