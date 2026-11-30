#include <dlssnr/LayerResolution.h>
#include <dlssnr/NrVkRecordings.h>
#include <shaders/dlssnr/DlssNr_Spatial.h>
#include <cassert>
#include <optional>

int main()
{
    using namespace DlssNr::LayerResolution;
    Percent setting;
    setting.LoadIfAbsent(std::nullopt);
    assert(!setting.Read());
    setting.LoadIfAbsent(999);
    setting.LoadIfAbsent(50);
    assert(setting.Read() == MaxPercent);
    setting.Store(3);
    assert(setting.Read() == MinPercent);
    setting.Store(std::nullopt);
    assert(!setting.Read());
    std::array<std::optional<unsigned>, DlssNr::MaxPassCount> options {};
    const Extent native {1920, 1080};
    const auto plan = [&](float core, unsigned count, Extent grid, bool packed = false) {
        return Layout(Resolve(core, count, options), native, grid, packed, DlssNr::Spatial::AlignedExtent);
    };
    assert(plan(1, 6, native).conversions == 0);
    options[0] = 50;
    assert(Resolve(.75f, 1, options).shared == .75f && plan(.75f, 1, {1440, 816}).conversions == 0);
    auto mixed = plan(1, 2, native);
    assert((mixed.For(0, native) == Extent{960, 544}) && mixed.For(1, native) == native && mixed.conversions == 2);
    options[2] = 50;
    options[5] = 200;
    const Extent high {3840, 2160};
    assert(Resolve(1.f, 6, options).shared == 2.f);
    mixed = plan(1, 6, high);
    assert(mixed.owner[2] == 0 && mixed.owner[3] == 1 && mixed.conversions == 10);
    assert(mixed.For(5, high) == high && mixed.For(1, high) == native);
    const auto packed = plan(1, 3, {1536, 864}, true);
    assert((packed.custom[0] == Extent{768, 432}));
    options[1] = 50;
    assert(Resolve(.67f, 3, options).shared == .5f && plan(.67f, 3, {960, 544}).conversions == 0);
    options[1].reset();
    assert(Resolve(.67f, 2, options).layer[1] == .67f);
    assert(Resolve(.8f, 2, options).layer[1] == .8f);
    options[0] = 1;
    assert(Resolve(1.f, 2, options).layer[0] == .25f);
    options[0] = 999;
    assert(Resolve(1.f, 2, options).layer[0] == 2.f);

    namespace Records = DlssNr::VkNrRecordings;
    auto command = reinterpret_cast<VkCommandBuffer>(uintptr_t{1});
    auto pool = reinterpret_cast<VkCommandPool>(uintptr_t{2});
    VkSubmitInfo submit {};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &command;
    const auto reusable = Records::Track(command, pool, false, true);
    Records::Submitted(VK_SUCCESS, reusable, 1, &submit);
    assert(!Records::CanDrain() && !Records::Closed(reusable));
    Records::DiscardPool(pool, reusable);
    assert(Records::CanDrain() && Records::Closed(reusable));
    const auto once = Records::Track(command, pool, true, true);
    Records::Submitted(VK_ERROR_DEVICE_LOST, once, 1, &submit);
    assert(!Records::CanDrain());
    Records::Submitted(VK_SUCCESS, once, 1, &submit);
    assert(Records::CanDrain() && !Records::Closed(once));
    Records::Discard(1, &command, once);
    const auto latest = Records::Track(command, pool, true, false);
    Records::Submitted(VK_SUCCESS, once, 1, &submit);
    assert(!Records::CanDrain());
    Records::Submitted(VK_SUCCESS, latest, 1, &submit);
    assert(Records::Closed(latest));
}
