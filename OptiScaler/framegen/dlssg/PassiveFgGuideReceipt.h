// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <runtime/GuideDiagnostics.h>

// Passive generic DX11-w-DX12 -> DLSSG guide receipt state.
// Observation only: never grants preview/readback, FG admission, or GPU retirement.
namespace dlssg::passive_guide
{
struct OwnerKey
{
    uintptr_t device = 0;
    uintptr_t queue = 0;
    uintptr_t swapchain = 0;
    uint64_t epoch = 0;

    bool operator==(const OwnerKey&) const = default;
};

struct TagSide
{
    bool accepted = false;
    uint64_t scopeSerial = 0;
    uint64_t evaluateOrdinal = 0;
    uint64_t providerFrame = 0;
    uint64_t generation = 0;
    uint32_t slot = 0;
    uint32_t token = 0;
    uintptr_t cmdList = 0;
    OwnerKey owner {};
    GuideDiagnostics::Resource resource {};
    bool flipped = false;
    bool depthFlipY = false;
    bool motionFlipY = false;
    bool motionYInverted = false;
};

enum class FinalizeResult : uint8_t
{
    Ignored,
    AcceptedPair,
    IncompleteMissingDepth,
    IncompleteMissingMotion,
    IncompleteNeither,
    MismatchedPair,
    InvalidatedReentry
};

struct SlotReceipt
{
    bool open = false;
    bool pairAccepted = false;
    bool submitted = false;
    bool invalidated = false;
    uint64_t scopeSerial = 0;
    uint64_t evaluateOrdinal = 0;
    uint64_t sourceFrame = 0;
    uint64_t providerFrame = 0;
    uint64_t generation = 0;
    uint32_t slot = 0;
    uintptr_t cmdList = 0;
    OwnerKey owner {};
    TagSide depth {};
    TagSide motion {};

    void Reset() noexcept
    {
        *this = {};
    }

    void Invalidate() noexcept
    {
        open = false;
        pairAccepted = false;
        submitted = false;
        invalidated = true;
    }

    void Begin(uint64_t serial, uint64_t evalOrdinal, uint64_t srcFrame, uint64_t provFrame,
               uint64_t gen, uint32_t slotIndex, uintptr_t list, OwnerKey own) noexcept
    {
        *this = {};
        scopeSerial = serial;
        evaluateOrdinal = evalOrdinal;
        sourceFrame = srcFrame;
        providerFrame = provFrame;
        generation = gen;
        slot = slotIndex;
        cmdList = list;
        owner = own;
        open = (serial != 0 && list != 0);
    }

    bool RecordTag(bool isDepth, uint64_t evalOrdinal, uint64_t provFrame, uint64_t gen,
                   uint32_t slotIndex, uintptr_t list, OwnerKey own, uint32_t token,
                   const GuideDiagnostics::Resource& res, bool flipped,
                   bool depthFlipY, bool motionFlipY, bool motionYInverted) noexcept
    {
        if (!open || invalidated || list == 0 || !res.present || res.width == 0 || res.height == 0 ||
            slotIndex != slot || provFrame != providerFrame || gen != generation ||
            list != cmdList || !(own == owner) || evalOrdinal != evaluateOrdinal)
        {
            return false;
        }

        TagSide& side = isDepth ? depth : motion;
        if (side.accepted)
            return false;

        side.accepted = true;
        side.scopeSerial = scopeSerial;
        side.evaluateOrdinal = evalOrdinal;
        side.providerFrame = provFrame;
        side.generation = gen;
        side.slot = slotIndex;
        side.token = token;
        side.cmdList = list;
        side.owner = own;
        side.resource = res;
        side.flipped = flipped;
        side.depthFlipY = depthFlipY;
        side.motionFlipY = motionFlipY;
        side.motionYInverted = motionYInverted;
        return true;
    }

    FinalizeResult Finish(uint64_t serial, uint64_t evalOrdinal, uint64_t provFrame,
                          uint64_t gen, uint32_t slotIndex, OwnerKey own) noexcept
    {
        if (!open || serial == 0 || serial != scopeSerial)
            return FinalizeResult::Ignored;

        open = false;

        if (invalidated || slotIndex != slot || provFrame != providerFrame || gen != generation ||
            !(own == owner) || evalOrdinal != evaluateOrdinal)
        {
            Invalidate();
            return FinalizeResult::InvalidatedReentry;
        }

        if (!depth.accepted && !motion.accepted)
        {
            Invalidate();
            return FinalizeResult::IncompleteNeither;
        }
        if (!depth.accepted)
        {
            Invalidate();
            return FinalizeResult::IncompleteMissingDepth;
        }
        if (!motion.accepted)
        {
            Invalidate();
            return FinalizeResult::IncompleteMissingMotion;
        }

        const bool pairMatches =
            depth.scopeSerial == scopeSerial && motion.scopeSerial == scopeSerial &&
            depth.evaluateOrdinal == evaluateOrdinal && motion.evaluateOrdinal == evaluateOrdinal &&
            depth.slot == slot && motion.slot == slot &&
            depth.providerFrame == providerFrame && motion.providerFrame == providerFrame &&
            depth.generation == generation && motion.generation == generation &&
            depth.owner == owner && motion.owner == owner &&
            depth.cmdList == cmdList && motion.cmdList == cmdList &&
            depth.token == motion.token;

        if (!pairMatches)
        {
            Invalidate();
            return FinalizeResult::MismatchedPair;
        }

        pairAccepted = true;
        return FinalizeResult::AcceptedPair;
    }

    bool CanSubmit(uint32_t slotIndex, uintptr_t list, uint64_t obsFrame, uint64_t obsGen,
                   OwnerKey own) const noexcept
    {
        return pairAccepted && !open && !submitted && !invalidated &&
               slotIndex == slot && list != 0 && list == cmdList &&
               obsFrame == providerFrame && obsGen == generation && own == owner &&
               depth.accepted && motion.accepted && depth.token == motion.token;
    }

    void MarkSubmitted() noexcept
    {
        submitted = true;
    }
};
} // namespace dlssg::passive_guide
