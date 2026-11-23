from pathlib import Path


def check_menu(source):
    inspector = source.split('void RenderZzmiInspector(', 1)[1].split('void MenuCommon::RenderGimiSettings(', 1)[0]
    panel = source.split('void MenuCommon::RenderGimiSettings(', 1)[1].split('\nvoid MenuCommon::', 1)[0]
    enabled = panel.index('if (MenuText::Checkbox(')
    show = panel.index('if (zenless) RenderZzmiInspector(route, enabled);')
    assert enabled < show < panel.index('if (MenuText::BeginCombo(', enabled)
    assert 'return;' not in panel[enabled:show]
    assert inspector.index('###zzmi.capture') < inspector.index('if (route != MiRoute::Dx12)') < inspector.index('return;', inspector.index('if (route != MiRoute::Dx12)')) < inspector.index('###zzmi.arm')
    assert inspector.index('ImGui::BeginDisabled(!enabled || busy)') < inspector.index('zzmi::RequestCapture(') < inspector.index('ImGui::EndDisabled()')
    assert '###zzmi.capture' not in panel
    assert inspector.index('CapturePhase::Complete') < inspector.index('###zzmi.hide') < inspector.index('zzmi::SetDrawHidden(report.sequence, index, hidden)')
    assert '(!entry.canHide && !hidden)' in inspector


if __name__ == '__main__':
    common = Path(__file__).resolve().parents[1] / 'menu_common.cpp'
    check_menu(common.read_text(encoding='utf-8-sig'))
    print('PASS ZZMI menu wiring: visible before package selection; only the native, enabled record command can arm')
