"""Exercise the production FG pacing admission with fresh and absent SR input.

The CPU fixture extracts the actual lambda and uses the real pacing policy.
No game, graphics API or SDK is loaded. --legacy-gap-pacing must fail.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--legacy-gap-pacing", action="store_true")
args = parser.parse_args()
source = (ROOT / "OptiScaler/hooks/FG_Hooks.cpp").read_text(encoding="utf-8-sig")
begin = source.index("const auto fgPacingActive = [&]() {")
end = source.index("\n    };", begin) + len("\n    };")
admission = source[begin:end]
if args.legacy_gap_pacing:
    current_gate = "const bool runtimePacing = !starRailSourceFallback && nativeSourcePacingAdmitted;"
    if admission.count(current_gate) != 1:
        parser.error("legacy gap mutation must match exactly one production gate")
    admission = admission.replace(
        current_gate,
        "const bool runtimePacing = (!starRailSourceFallback || starRailF5DsScheduling) && nativeSourcePacingAdmitted;",
        1,
    )
fixture = r'''
#include <framegen/FgSourcePacing.h>
#include <cstdio>
#include <stdexcept>
struct Setting { bool value = true; bool value_or_default() const { return value; } };
struct Config { Setting FGEnabled; };
struct Feature {
    bool active = true, paused = false;
    bool IsActive() const { return active; }
    bool IsPaused() const { return paused; }
};
unsigned checks = 0;
void Check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
int main() try {
    Config configuration; auto* config = &configuration;
    Feature feature; auto* fg = &feature;
    struct { Feature* currentFG; } state{fg};
    bool starRailSourceFallback = false, starRailSourceFailed = false;
    bool nativeSourcePacingAdmitted = true;
    [[maybe_unused]] bool starRailF5DsScheduling = true;
    // INSERT_ADMISSION
    const auto decision = [&] {
        return framegen::SelectSourcePacing({framegen::PacingRole::Source,
            true, true, true, fgPacingActive(), true, true,
            false, false, false, true, false, 5});
    };
    Check(decision().reflexSleep && decision().generatedFrames == 5,
          "fresh real input retains the requested FG pacing");
    starRailSourceFallback = true;
    for (unsigned i = 0; i != 300; ++i) {
        const auto d = decision();
        Check(!d.fgActive && !d.reflexSleep && d.generatedFrames == 0,
              "retained provider cannot pace a missing source on the frozen SR token");
        Check(d.frameLimit, "an explicit base-frame cap remains available during a gap");
    }
    Check(feature.active && configuration.FGEnabled.value,
          "input gaps preserve provider residency and the user's FG selection");
    starRailSourceFallback = false;
    Check(decision().reflexSleep && decision().generatedFrames == 5,
          "a fresh source restores normal pacing immediately");
    nativeSourcePacingAdmitted = false;
    const auto rejected = decision();
    Check(!rejected.fgActive && !rejected.reflexSleep && rejected.generatedFrames == 0 && rejected.frameLimit,
          "rejected native source keeps only the base-frame cap");
    nativeSourcePacingAdmitted = true;
    starRailSourceFailed = true;
    Check(!decision().reflexSleep, "a failed source cannot sleep");
    starRailSourceFailed = false;
    feature.paused = true;
    Check(!decision().fgActive, "paused provider remains inactive");
    feature.paused = false;
    configuration.FGEnabled.value = false;
    Check(!decision().fgActive, "user Off remains inactive");
    configuration.FGEnabled.value = true;
    Feature other; state.currentFG = &other;
    Check(!decision().fgActive, "a replaced provider cannot pace");
    state.currentFG = fg;
    starRailF5DsScheduling = false;
    Check(decision().reflexSleep, "ordinary non-gap providers retain their pacing");
    feature.active = false;
    Check(!decision().fgActive, "inactive provider remains inactive");
    fg = nullptr;
    Check(!decision().fgActive, "absent provider remains inactive");
    std::printf("PASS %u source-gap pacing CPU checks\n", checks);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what()); return 1;
}
'''.replace("// INSERT_ADMISSION", admission)
scratch_root = ROOT / "build"
if ROOT.drive.casefold() != "d:" or scratch_root.resolve() != scratch_root:
    parser.error("GapPacing requires build scratch inside the D: worktree")
scratch_root.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix="starrail-gap-pacing-", dir=scratch_root) as temporary:
    directory = Path(temporary)
    child_env = os.environ.copy()
    for name in ("CL", "_CL_", "LINK", "_LINK_", "VSCMD_DEBUG"):
        child_env.pop(name, None)
    child_env.update(TEMP=temporary, TMP=temporary, TMPDIR=temporary, VSCMD_SKIP_SENDTELEMETRY="1")
    cpp = directory / "fixture.cpp"
    cpp.write_text(fixture, encoding="utf-8")
    exe = directory / "fixture.exe"
    batch = directory / "compile.cmd"
    batch.write_text(
        '@echo off\ncall "D:\\VS2022BuildTools\\Common7\\Tools\\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 -startdir=none\n'
        'if errorlevel 1 exit /b %errorlevel%\n'
        f'cl /nologo /std:c++20 /EHsc /W4 /WX /Od /I"{ROOT / "OptiScaler"}" /Fe:"{exe}" /Fo:"{directory / "fixture.obj"}" "{cpp}"\n'
        'exit /b %errorlevel%\n', encoding="utf-8", newline="\r\n",
    )
    compiled = subprocess.run(["cmd.exe", "/d", "/c", batch.name], cwd=directory, env=child_env)
    if compiled.returncode:
        parser.exit(2, f"GapPacing compilation failed (exit {compiled.returncode})\n")
    completed = subprocess.run([str(exe)], cwd=directory, env=child_env)
raise SystemExit(completed.returncode)
