"""Extract the descriptor heap registration and lookups for the WARP fixture."""

from pathlib import Path


def section(source, start, end):
    offset = source.index(start)
    return source[offset:source.index(end, offset)]


root = Path(__file__).resolve().parents[3]
tracking = root / "OptiScaler/resource_tracking"
header = (tracking / "ResTrack_dx12.h").read_text(encoding="utf-8-sig")
source = (tracking / "ResTrack_dx12.cpp").read_text(encoding="utf-8-sig")
heap_info = section(header, "struct HeapInfo :", "    bool GetByIndex(") + "};\n"
registry = section(source, "static std::shared_mutex _heapRegistryMutex;", "void __stdcall ResTrack_Dx12::ResourceDestroyed(")
lookups = section(source, "static std::shared_ptr<HeapInfo> FindHeapByCpuHandle(", "#pragma endregion")
creation = section(source, "HRESULT ResTrack_Dx12::hkCreateDescriptorHeap(", "void ResTrack_Dx12::hkCopyDescriptors(")

output = root / "build/common-core-tests/DescriptorHeapRangesProduction.inl"
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text("\n".join((heap_info, registry, lookups, creation)), encoding="utf-8")
