#pragma once

#include "GimiConfig.h"
#include <optional>

namespace gimi
{
std::optional<Diagnostic> AdaptHostConfig(Config& config, HostGraphicsApi api);
}
