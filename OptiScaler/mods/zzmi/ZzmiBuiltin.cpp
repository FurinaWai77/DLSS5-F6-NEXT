#include "ZzmiBuiltin.h"
#include <Windows.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace zzmi
{
gimi::LoadResult LoadPhoenixCard()
{
    const auto module = reinterpret_cast<HMODULE>(&__ImageBase);
    const auto resource = FindResourceW(module, L"F6_ZZMI_PHOENIX_BODY_D", MAKEINTRESOURCEW(10));
    const auto bytes = resource ? SizeofResource(module, resource) : 0;
    const auto handle = bytes ? LoadResource(module, resource) : nullptr;
    const auto* text = handle ? static_cast<const char*>(LockResource(handle)) : nullptr;
    if (!text) return {nullptr, {{gimi::DiagnosticCode::MissingDependency, {}, "Missing built-in Phoenix Body D resource"}}};
    return gimi::LoadInlineRules("PhoenixBodyD.ini", {text, bytes});
}
}
