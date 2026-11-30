#!/usr/bin/env python3
"""Idempotently apply or verify the HoYo emissive/sclera MXAO patch on MartysMods_MXAO.fx."""
from __future__ import annotations

import argparse
from pathlib import Path
import sys


UNIFORMS_ANCHOR = """\
    ui_tooltip = "Blend basic geometry normals with Launchpad's smoothed normals.\\nRequires MXAO_USE_LAUNCHPAD_NORMALS=1 and Launchpad before MXAO.\\n0 = original depth normals; 1 = smoothed normals. This does not change silhouettes.";
> = 1.0;"""

UNIFORMS_PATCH = UNIFORMS_ANCHOR + """

uniform float HOYO_EMISSIVE_PROTECT <
    ui_type = "slider";
    ui_label = "HoYo: Emissive Protection";
    ui_min = 0.0; ui_max = 2.0; ui_step = 0.01;
    ui_category = "HoYo Character Smoothing";
    ui_tooltip = "Preserve HDR emissive glow and prevent MXAO darkening or color blowup on bright glowing materials.";
> = 1.0;

uniform float HOYO_BRIGHT_PROTECT <
    ui_type = "slider";
    ui_label = "HoYo: Bright / Sclera Protection";
    ui_min = 0.0; ui_max = 1.0; ui_step = 0.01;
    ui_category = "HoYo Character Smoothing";
    ui_tooltip = "Attenuate AO on bright neutral surfaces such as anime eye sclera while keeping scene and face shading.";
> = 0.75;

uniform float HOYO_RECESS_BIAS <
    ui_type = "slider";
    ui_label = "HoYo: Eye / Recess Cutout Bias";
    ui_min = 0.0; ui_max = 0.5; ui_step = 0.01;
    ui_category = "HoYo Character Smoothing";
    ui_tooltip = "Soften harsh over-occlusion inside shallow cutout recesses such as anime eye sockets behind bangs/lids.";
> = 0.12;"""

CUTOUT_OLD = """\
                    float falloff = rcp(1 + ddotd * falloff_factor);
                    samplehorizoncos = lerp(lowesthorizoncos, samplehorizoncos, falloff);"""

CUTOUT_NEW = """\
                    float falloff = rcp(1 + ddotd * falloff_factor);
                    float near_char = 1.0 - smoothstep(0.008, 0.020, d);
                    float cutout = saturate(HOYO_RECESS_BIAS) * near_char * edge_weight * saturate(1.0 - ddotd * falloff_factor * 4.0) * smoothstep(0.55, 0.96, samplehorizoncos);
                    samplehorizoncos = lerp(lowesthorizoncos, samplehorizoncos, falloff * (1.0 - cutout));"""

FILTER_OLD = """\
void Filter2PS(in VSOUT i, out float3 o : SV_Target0)
{    
    float mxao = 0;
#ifndef _MARTYSMODS_TAAU_SCALE
    [branch]
    if(MXAO_FILTER_SIZE == 2)
        mxao = filter(i.uv, sMXAOTex2, 1).x;
    else if(MXAO_FILTER_SIZE == 1)
        mxao = filter(i.uv, sMXAOTex1, 1).x;
    else 
        mxao = tex2Dlod(sMXAOTex1, i.uv, 0).x;
#else //_MARTYSMODS_TAAU_SCALE   
    mxao = tex2D(sMXAOTexAccum, i.uv).x;
#endif //_MARTYSMODS_TAAU_SCALE
    float3 color = tex2D(ColorInput, i.uv).rgb;
    color *= color;
    color = color * rcp(1.1 - color);
    color *= mxao;
    color = 1.1 * color * rcp(color + 1.0);
    color = sqrt(color);

    o = MXAO_DEBUG_VIEW_ENABLE ? mxao : color;"""

FILTER_NEW = """\
void Filter2PS(in VSOUT i, out float3 o : SV_Target0)
{    
    float2 aoDepth = 0;
#ifndef _MARTYSMODS_TAAU_SCALE
    [branch]
    if(MXAO_FILTER_SIZE == 2)
        aoDepth = filter(i.uv, sMXAOTex2, 1);
    else if(MXAO_FILTER_SIZE == 1)
        aoDepth = filter(i.uv, sMXAOTex1, 1);
    else 
        aoDepth = tex2Dlod(sMXAOTex1, i.uv, 0).xy;
#else //_MARTYSMODS_TAAU_SCALE   
    float4 accum = tex2D(sMXAOTexAccum, i.uv);
    aoDepth = float2(accum.x, accum.w);
#endif //_MARTYSMODS_TAAU_SCALE
    float mxao = aoDepth.x;
    float linDepth = abs(aoDepth.y);
    float3 color = tex2D(ColorInput, i.uv).rgb;
    float3 base = max(color, 0.0);
    float peak = max(base.r, max(base.g, base.b));
    float minC = min(base.r, min(base.g, base.b));
    float percMin = sqrt(max(minC, 0.0));
    float whiteness = saturate(minC / max(peak, 1e-4));

    float nearChar = 1.0 - smoothstep(0.008, 0.020, linDepth);
    float emissiveProtect = smoothstep(1.35, 3.0, peak) * saturate(HOYO_EMISSIVE_PROTECT);
    float scleraProtect = nearChar * smoothstep(0.78, 0.93, whiteness) * smoothstep(0.82, 0.96, percMin) * saturate(HOYO_BRIGHT_PROTECT);
    mxao = lerp(mxao, 1.0, saturate(max(emissiveProtect, scleraProtect)));

    float3 hdrExcess = max(base - 1.0, 0.0);
    float3 sdrPart = min(base, 1.0);
    float3 sdrSq = sdrPart * sdrPart;
    sdrSq = sdrSq * rcp(max(1.1 - sdrSq, 0.1));
    sdrSq *= mxao;
    sdrSq = 1.1 * sdrSq * rcp(sdrSq + 1.0);
    float3 outColor = sqrt(max(sdrSq, 0.0)) + hdrExcess;

    o = MXAO_DEBUG_VIEW_ENABLE ? mxao : outColor;"""


def normalize(text: str) -> str:
    return text.replace("\r\n", "\n")


def check_patched(text: str) -> list[str]:
    norm = normalize(text)
    missing = []
    if UNIFORMS_PATCH not in norm:
        missing.append("HoYo Character Smoothing uniforms")
    if CUTOUT_NEW not in norm:
        missing.append("MXAOFused cutout bias")
    if FILTER_NEW not in norm:
        missing.append("Filter2PS HDR-safe emissive/sclera protection")
    return missing


def apply_patch(path: Path) -> int:
    raw = path.read_bytes().decode("utf-8")
    eol = "\r\n" if "\r\n" in raw else "\n"
    norm = normalize(raw)
    if not check_patched(norm):
        print(f"ALREADY_PATCHED: {path}")
        return 0
    if UNIFORMS_PATCH not in norm:
        if UNIFORMS_ANCHOR not in norm:
            print(f"ERROR: missing uniform anchor in {path}", file=sys.stderr)
            return 2
        norm = norm.replace(UNIFORMS_ANCHOR, UNIFORMS_PATCH, 1)
    if CUTOUT_NEW not in norm:
        if CUTOUT_OLD not in norm:
            print(f"ERROR: missing cutout anchor in {path}", file=sys.stderr)
            return 2
        norm = norm.replace(CUTOUT_OLD, CUTOUT_NEW, 1)
    if FILTER_NEW not in norm:
        if FILTER_OLD not in norm:
            print(f"ERROR: missing Filter2PS anchor in {path}", file=sys.stderr)
            return 2
        norm = norm.replace(FILTER_OLD, FILTER_NEW, 1)
    missing = check_patched(norm)
    if missing:
        print(f"ERROR: incomplete patch ({missing})", file=sys.stderr)
        return 2
    path.write_bytes(norm.replace("\n", eol).encode("utf-8"))
    print(f"APPLIED_PATCH: {path}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--check", type=Path, help="Verify MartysMods_MXAO.fx has all expected blocks.")
    group.add_argument("--apply", type=Path, help="Apply the HoYo MXAO patch idempotently.")
    args = parser.parse_args()
    if args.check:
        text = args.check.read_bytes().decode("utf-8")
        missing = check_patched(text)
        if missing:
            print(f"MISSING: {args.check} -> {', '.join(missing)}", file=sys.stderr)
            return 1
        print(f"PASS: {args.check}")
        return 0
    return apply_patch(args.apply)


if __name__ == "__main__":
    raise SystemExit(main())
