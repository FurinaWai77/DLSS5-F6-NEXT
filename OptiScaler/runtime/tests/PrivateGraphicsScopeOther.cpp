#include <runtime/PrivateGraphicsScope.h>

bool PrivateGraphicsScopeActiveFromOtherTranslationUnit()
{
    return PrivateGraphics::Active();
}

void ObserveDescriptorMirrorBypassFromOtherTranslationUnit(const void* description)
{
    PrivateGraphics::DescriptorMirror::ObserveHeapBypass(description);
}
