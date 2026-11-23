#define CINTERFACE
#include <d3d12.h>
#include <mods/zzmi/ZzmiPipelineSlots.h>

static_assert(offsetof(ID3D12GraphicsCommandListVtbl, IASetPrimitiveTopology) == zzmi::slots::PrimitiveTopology * sizeof(void*));

static_assert(offsetof(ID3D12Device1Vtbl, CreatePipelineLibrary) == zzmi::slots::CreateLibrary * sizeof(void*));
static_assert(offsetof(ID3D12Device2Vtbl, CreatePipelineState) == zzmi::slots::CreateStream * sizeof(void*));
static_assert(offsetof(ID3D12PipelineLibraryVtbl, LoadGraphicsPipeline) == zzmi::slots::LoadGraphics * sizeof(void*));
static_assert(offsetof(ID3D12PipelineLibrary1Vtbl, LoadPipeline) == zzmi::slots::LoadStream * sizeof(void*));
