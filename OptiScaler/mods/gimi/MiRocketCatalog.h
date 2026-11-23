#pragma once

#include "GimiConfig.h"
#include "GimiSelection.h"
#include <atomic>

namespace gimi
{
struct RocketPackage
{
    std::string name;
    runtime::Selection selection;
};

std::vector<RocketPackage> DiscoverRocketPackages(runtime::Game game, HostGraphicsApi api,
    const std::filesystem::path& selectedHost = {});

class RocketCatalogScan
{
public:
    static std::shared_ptr<const RocketCatalogScan> Start(runtime::Game game, HostGraphicsApi api,
        std::filesystem::path selectedHost);
    bool Matches(runtime::Game game, HostGraphicsApi api, const std::filesystem::path& selectedHost) const
    {
        return game == game_ && api == api_ && selectedHost == selectedHost_;
    }
    const std::vector<RocketPackage>* Packages() const
    {
        return ready_.load(std::memory_order_acquire) ? &packages_ : nullptr;
    }

private:
    RocketCatalogScan(runtime::Game game, HostGraphicsApi api, std::filesystem::path selectedHost)
        : game_(game), api_(api), selectedHost_(std::move(selectedHost)) {}
    runtime::Game game_;
    HostGraphicsApi api_;
    std::filesystem::path selectedHost_;
    std::vector<RocketPackage> packages_;
    std::atomic<bool> ready_ = false;
};
}
