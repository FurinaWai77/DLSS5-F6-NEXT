#pragma once

#include <mods/gimi/GimiConfig.h>
#include <mods/gimi/GimiSelection.h>

namespace zzmi
{
inline constexpr std::string_view PhoenixCardId = "f6-builtin:zzz/phoenix-body-d";

inline bool PhoenixCardAvailable(gimi::runtime::Game game, gimi::HostGraphicsApi api) noexcept
{
    return game == gimi::runtime::Game::ZenlessZoneZero && api == gimi::HostGraphicsApi::Dx12;
}

inline gimi::runtime::Selection PhoenixCardSelection()
{
    gimi::runtime::Selection selection;
    selection.enabled = true;
    selection.ini = PhoenixCardId;
    return selection;
}

gimi::LoadResult LoadPhoenixCard();
}
