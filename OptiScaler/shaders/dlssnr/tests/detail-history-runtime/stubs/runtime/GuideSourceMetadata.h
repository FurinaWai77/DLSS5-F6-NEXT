// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>
namespace GuideSourceMetadata {
struct Descriptor { std::uint64_t feature=0, context=0, generation=0, evaluateFrame=0; };
using Ptr = std::shared_ptr<const Descriptor>;
}
