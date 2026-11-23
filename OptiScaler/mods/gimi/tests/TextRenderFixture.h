#pragma once
#include <string>
#include <string_view>

namespace gimi::test
{
inline std::string TextRenderConfig(std::string_view blend)
{
    return R"ini([CommandListEntry]
run = CustomShaderFormatText
run = CustomShaderRenderText
[CustomShaderRenderText]
vs = Shaders/TextPrinter.hlsl
gs = Shaders/TextPrinter.hlsl
ps = Shaders/TextPrinter.hlsl
hs = null
ds = null
cs = null
depth_clip_enable = false
cull = none
blend = )ini" + std::string(blend) + R"ini(
topology = point_list
run = BuiltInCommandListUnbindAllRenderTargets
o0 = set_viewport no_view_cache bb
gs-t100 = ResourceFont
ps-t100 = ResourceFont
post gs-t100 = null
post ps-t100 = null
gs-t112 = ResourceTextPosition
gs-t113 = ResourceText
gs-t114 = ResourceTextParams
ps-t114 = ResourceTextParams
draw = 4096, 0
gs-t112 = null
gs-t113 = null
gs-t114 = null
ps-t114 = null
ResourceText = null
ResourceTextParams = null
[ResourceFont]
filename = Font.dds
[ResourceTextPosition]
type = StructuredBuffer
stride = 16
array = 4096
[ResourceText]
[ResourceTextParams]
[CustomShaderFormatText]
cs = Shaders/TextPrinter.hlsl
vs = null
ps = null
hs = null
ds = null
gs = null
cs-t100 = ResourceFont
if ResourceText !== null
cs-t113 = ResourceText
cs-t114 = ResourceTextParams
clear = ResourceTextPosition
cs-u0 = ResourceTextPosition
dispatch = 1, 1, 1
endif
cs-u0 = null
cs-t100 = null
cs-t113 = null
cs-t114 = null
)ini";
}
}
