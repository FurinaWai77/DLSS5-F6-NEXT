"""Exercise atomic observation using the actual legacy CustomOptional base."""
from pathlib import Path
import subprocess
import tempfile
import shutil

ROOT=Path(__file__).resolve().parents[3]
config=(ROOT / 'OptiScaler/Config.h').read_text(encoding='utf-8-sig')
config_source=(ROOT / 'OptiScaler/Config.cpp').read_text(encoding='utf-8-sig')
base=config[config.index('enum HasDefaultValue'):config.index('constexpr inline int UnboundKey')]
parse_bool=config_source[config_source.index('std::optional<bool> Config::readBool('):
                         config_source.index('// Only use for unsigned enums')].replace('Config::readBool', 'ReadIniBool')
format_bool=config_source[config_source.index('std::string GetBoolValue('):
                           config_source.index('template <typename T> std::string GetIntValue')]
placement_fields = ('DlssNrRunBeforeSr', 'DlssNrFinishedPicture', 'DlssNrGenshinPresentPipeline',
                    'DlssNrDeferredDlss', 'DlssNrLegacyGenshinScene')
placement_members = '\n'.join(next(line for line in config.splitlines() if f' {field} {{' in line)
                              for field in placement_fields)
placement_load = '\n'.join(next(line for line in config_source.splitlines() if f'{field}.set_from_config(' in line)
                           for field in placement_fields).replace('readBool(', 'ReadIniBool(')
placement_save = config_source[config_source.index('    target.SetValue("DlssNr", "FinishedPicture",'):
                               config_source.index('    target.SetValue("DlssNr", "Precision",')]
fixture=r'''
#include "runtime/ObservedSetting.h"
#include "integration/HoYoShadePolicy.h"
#include "upscalers/GameRoutePolicy.h"
#include <SimpleIni.h>
#include <array>
#include <concepts>
#include <string>
#include <string_view>
#include <cstdio>
#include <cstdlib>
#include <thread>
// BASE
unsigned checks=0;
void Check(bool ok,const char* message){++checks;if(!ok){std::fprintf(stderr,"FAILED: %s\n",message);std::abort();}}
enum class Choice {Off,On,Other};
static const CSimpleIniA* activeIni;
std::string readString(const std::string& section, const std::string& key, bool) {
    const auto* value = activeIni->GetValue(section.c_str(), key.c_str());
    return value ? value : "";
}
// INI_BOOL
using PlacementSetting = FramePipeline::ObservedSetting<CustomOptional<bool>,bool>;
struct PlacementConfig {
    // PLACEMENT_MEMBERS
    PlacementSetting DlssNrEnabled{false}, DlssNrReconstruction{false};
    float customLook{0.37f};
    void Load(const CSimpleIniA& ini) {
        activeIni = &ini;
        // PLACEMENT_LOAD
        activeIni = nullptr;
    }
    void Save(CSimpleIniA& target) const {
        // PLACEMENT_SAVE
    }
    GameRouting::NrPlacement Selected(GameRouting::Identity game, bool taaSource=false) const {
        return GameRouting::ResolveNrPlacement(game, taaSource, DlssNrGenshinPresentPipeline.ReadObserved(),
            DlssNrFinishedPicture.ReadObserved(), DlssNrRunBeforeSr.ObservedValue(), DlssNrDeferredDlss.ObservedValue());
    }
};
void CheckShippedProfile(const char* path, GameRouting::Identity game) {
    using GameRouting::NrPlacement;
    CSimpleIniA existing;
    Check(existing.LoadFile(path) >= 0, "load isolated shipped profile copy");
    PlacementConfig live;
    live.Load(existing);
    Check(live.Selected(game) == NrPlacement::FinishedPicture, "shipped profile starts in Present");
    constexpr std::array preservedKeys{"Enabled", "Preset", "Style", "Intensity", "Pass2Intensity", "WorkingScale", "Reconstruction"};
    std::array<std::string, preservedKeys.size()> original;
    for (size_t index = 0; index < preservedKeys.size(); ++index)
        original[index] = existing.GetValue("DlssNr", preservedKeys[index], "<absent>");
    for (const auto next : {NrPlacement::BeforeSr, NrPlacement::AfterSr, NrPlacement::FinishedPicture}) {
        GameRouting::SetNrPlacement(live, game, next);
        Check(live.Selected(game) == next, "live route selection takes effect");
        live.Save(existing);
        Check(existing.SaveFile(path) >= 0, "save placement to isolated profile copy");
        CSimpleIniA freshIni;
        Check(freshIni.LoadFile(path) >= 0, "reopen profile in fresh INI parser");
        PlacementConfig freshConfig;
        freshConfig.Load(freshIni);
        Check(freshConfig.Selected(game) == next, "route survives fresh config reopen");
        Check(!freshConfig.DlssNrDeferredDlss.ObservedValue() && !freshConfig.DlssNrLegacyGenshinScene.ObservedValue(),
              "competing placement remains inactive");
        for (size_t index = 0; index < preservedKeys.size(); ++index)
            Check(original[index] == freshIni.GetValue("DlssNr", preservedKeys[index], "<absent>"),
                  "switching route preserves NR enable, reconstruction and Look settings");
    }
    std::printf("Shipped profile %s: Present -> BeforeSR -> AfterSR -> Present, reopened all three edits\n", path);
}
void CheckPlacement() {
    using GameRouting::Identity;
    using GameRouting::NrPlacement;
    struct IniCase { const char* finished; const char* scene; const char* before; NrPlacement expected; };
    for (const auto& test : std::array {
        IniCase {nullptr, nullptr, nullptr, NrPlacement::SourceOutput},
        IniCase {"auto", "auto", "auto", NrPlacement::SourceOutput},
        IniCase {"true", "auto", "false", NrPlacement::FinishedPicture},
        IniCase {"true", "true", "false", NrPlacement::SourceOutput},
        IniCase {"true", "false", "false", NrPlacement::FinishedPicture},
        IniCase {"false", "auto", "false", NrPlacement::AfterSr},
        IniCase {"false", "auto", "true", NrPlacement::BeforeSr},
        IniCase {"auto", "false", nullptr, NrPlacement::AfterSr},
        IniCase {"auto", "auto", "true", NrPlacement::BeforeSr} }) {
        CSimpleIniA initial;
        if (test.finished) initial.SetValue("DlssNr", "FinishedPicture", test.finished);
        if (test.scene) initial.SetValue("DlssNr", "GenshinPresentPipeline", test.scene);
        if (test.before) initial.SetValue("DlssNr", "RunBeforeSR", test.before);
        PlacementConfig original;
        original.Load(initial);
        Check(original.Selected(Identity::Genshin)==test.expected,"placement from initial INI");
        CSimpleIniA saved;
        original.Save(saved);
        std::string serialized;
        Check(saved.Save(serialized)>=0,"serialize first placement save");
        CSimpleIniA reopened;
        Check(reopened.LoadData(serialized)>=0,"open saved placement in fresh INI reader");
        PlacementConfig fresh;
        fresh.Load(reopened);
        Check(fresh.Selected(Identity::Genshin)==test.expected,"same placement on fresh reopen");
        Check(fresh.DlssNrFinishedPicture.ReadObserved()==original.DlssNrFinishedPicture.ReadObserved(),"FinishedPicture presence round-trips");
        Check(fresh.DlssNrGenshinPresentPipeline.ReadObserved()==original.DlssNrGenshinPresentPipeline.ReadObserved(),"scene selector presence round-trips");
        Check(fresh.Selected(Identity::Genshin,true)==NrPlacement::SourceOutput,"TAA override does not use saved placement");
        Check(fresh.Selected(Identity::Genshin)==test.expected,"TAA override never changes saved placement");
    }
    for (const auto game : {Identity::Genshin,Identity::StarRail,Identity::ZenlessZoneZero}) {
        for (const auto chosen : {NrPlacement::AfterSr,NrPlacement::BeforeSr,NrPlacement::FinishedPicture,NrPlacement::SourceOutput}) {
            if (chosen==NrPlacement::SourceOutput && game!=Identity::Genshin) continue;
            PlacementConfig menu;
            menu.DlssNrDeferredDlss=true;
            GameRouting::SetNrPlacement(menu, game, chosen);
            CSimpleIniA saved;
            menu.Save(saved);
            std::string serialized;
            Check(saved.Save(serialized)>=0,"serialize first menu save");
            CSimpleIniA reopened;
            Check(reopened.LoadData(serialized)>=0,"fresh INI parses menu save");
            PlacementConfig fresh;
            fresh.Load(reopened);
            Check(fresh.Selected(game)==chosen,"real menu edit survives first reopen");
            Check(game==Identity::Genshin || !fresh.DlssNrGenshinPresentPipeline.ReadObserved(),"other games do not save Genshin flag");
        }
    }
    CSimpleIniA genshinProfile;
    genshinProfile.SetValue("DlssNr", "FinishedPicture", "true");
    genshinProfile.SetValue("DlssNr", "GenshinPresentPipeline", "false");
    PlacementConfig toggled;
    toggled.Load(genshinProfile);
    Check(toggled.Selected(Identity::Genshin)==NrPlacement::FinishedPicture,"explicit Genshin present at startup");
    for (const auto choice : {NrPlacement::BeforeSr,NrPlacement::FinishedPicture}) {
        GameRouting::SetNrPlacement(toggled,Identity::Genshin,choice);
        Check(toggled.Selected(Identity::Genshin)==choice,"Genshin placement changes on the same config instance");
    }
    Check(!toggled.DlssNrGenshinPresentPipeline.ObservedValue() && !toggled.DlssNrRunBeforeSr.ObservedValue() &&
          !toggled.DlssNrDeferredDlss.ObservedValue(),"returning to present leaves no competing placement active");
    toggled.Save(genshinProfile);
    std::string switchedText;
    Check(genshinProfile.Save(switchedText)>=0,"serialize Genshin present after live round trip");
    CSimpleIniA restartedProfile;
    Check(restartedProfile.LoadData(switchedText)>=0,"parse Genshin live round trip on restart");
    PlacementConfig restarted;
    restarted.Load(restartedProfile);
    Check(restarted.Selected(Identity::Genshin)==NrPlacement::FinishedPicture,"Genshin present survives round trip and restart");
    struct VolatileCase { std::optional<bool> finished, scene; bool transientFinished, transientScene; NrPlacement expected; };
    for (const auto& test : std::array {
        VolatileCase {false, true, true, false, NrPlacement::SourceOutput},
        VolatileCase {true, false, false, true, NrPlacement::FinishedPicture},
        VolatileCase {std::nullopt, std::nullopt, true, false, NrPlacement::SourceOutput} }) {
        PlacementConfig live;
        live.DlssNrFinishedPicture.set_from_config(test.finished);
        live.DlssNrGenshinPresentPipeline.set_from_config(test.scene);
        live.DlssNrFinishedPicture.set_volatile_value(test.transientFinished);
        live.DlssNrGenshinPresentPipeline.set_volatile_value(test.transientScene);
        Check(live.DlssNrFinishedPicture.ReadObserved()==test.transientFinished,"live finished placement observes volatile override");
        Check(live.DlssNrGenshinPresentPipeline.ReadObserved()==test.transientScene,"live scene placement observes volatile override");
        CSimpleIniA saved;
        live.Save(saved);
        std::string serialized;
        Check(saved.Save(serialized)>=0,"serialize while both settings are volatile");
        CSimpleIniA reopened;
        Check(reopened.LoadData(serialized)>=0,"reopen saved non-volatile placement");
        PlacementConfig fresh;
        fresh.Load(reopened);
        Check(fresh.DlssNrFinishedPicture.ReadObserved()==test.finished,"save original explicit or automatic FinishedPicture");
        Check(fresh.DlssNrGenshinPresentPipeline.ReadObserved()==test.scene,"save original explicit or automatic scene selector");
        Check(fresh.Selected(Identity::Genshin)==test.expected,"temporary override cannot leak into next process");
    }
}
void CheckLegacyScenePlacement() {
    using GameRouting::Identity;
    using GameRouting::NrPlacement;
    using GameRouting::SetNrPlacement;
    using GameRouting::UseLegacyGenshinScene;
    constexpr auto genshin = Identity::Genshin;
    constexpr auto legacy = NrPlacement::LegacyGenshinScene;
    for (const auto game : {genshin, Identity::StarRail, Identity::ZenlessZoneZero}) {
        CSimpleIniA ini;
        ini.SetValue("DlssNr", "FinishedPicture", "true");
        PlacementConfig present;
        present.Load(ini);
        Check(present.Selected(game) == NrPlacement::FinishedPicture, "shipped Present selection is unchanged");
        Check(!UseLegacyGenshinScene(present, game, false), "legacy reconstruction defaults off");
        if (game != genshin) {
            SetNrPlacement(present, game, legacy);
            Check(present.Selected(game) == NrPlacement::FinishedPicture, "other games cannot select legacy scene");
            present.Save(ini);
            Check(!ini.GetValue("DlssNr", "LegacyGenshinScene"), "other game placement does not write new key");
        }
    }

    for (const auto next : {NrPlacement::SourceOutput, NrPlacement::FinishedPicture, NrPlacement::BeforeSr,
                            NrPlacement::AfterSr}) {
        PlacementConfig menu;
        menu.DlssNrFinishedPicture = true;
        menu.DlssNrRunBeforeSr = true;
        menu.DlssNrDeferredDlss = true;
        SetNrPlacement(menu, genshin, legacy);
        Check(menu.Selected(genshin) == NrPlacement::SourceOutput, "legacy selection uses existing source route");
        Check(UseLegacyGenshinScene(menu, genshin, false), "legacy selection clears competing placement flags");
        Check(!UseLegacyGenshinScene(menu, genshin, true), "forced TAA source route cannot activate legacy");
        Check(!UseLegacyGenshinScene(menu, Identity::StarRail, false) &&
              !UseLegacyGenshinScene(menu, Identity::ZenlessZoneZero, false), "legacy route is Genshin-only");
        Check(!menu.DlssNrEnabled.ObservedValue() && !menu.DlssNrReconstruction.ObservedValue() &&
              menu.customLook == 0.37f, "selection preserves model enable, reconstruction enable and Look");
        CSimpleIniA ini;
        menu.Save(ini);
        std::string serialized;
        Check(ini.Save(serialized) >= 0, "serialize legacy selection");
        CSimpleIniA reopened;
        Check(reopened.LoadData(serialized) >= 0, "fresh INI parses legacy selection");
        PlacementConfig fresh;
        fresh.Load(reopened);
        Check(UseLegacyGenshinScene(fresh, genshin, false), "legacy and explicit scene route survive save and reopen");
        fresh.DlssNrLegacyGenshinScene.set_volatile_value(false);
        Check(!UseLegacyGenshinScene(fresh, genshin, false), "volatile suppression cannot activate legacy");
        fresh.Save(reopened);
        PlacementConfig persisted;
        persisted.Load(reopened);
        Check(UseLegacyGenshinScene(persisted, genshin, false), "volatile suppression never changes saved opt-in");
        SetNrPlacement(fresh, genshin, next);
        fresh.Save(reopened);
        Check(fresh.Selected(genshin) == next && !UseLegacyGenshinScene(fresh, genshin, false),
              "switching placement removes obsolete opt-in");
        Check(!reopened.GetValue("DlssNr", "LegacyGenshinScene"), "obsolete INI opt-in is deleted on save");
    }

    struct ManualCase { const char* competing; const char* scene; NrPlacement expected; };
    for (const auto& test : std::array {
        ManualCase {nullptr, "auto", NrPlacement::SourceOutput},
        ManualCase {"FinishedPicture", "auto", NrPlacement::FinishedPicture},
        ManualCase {"FinishedPicture", "false", NrPlacement::FinishedPicture},
        ManualCase {"FinishedPicture", "true", NrPlacement::SourceOutput},
        ManualCase {"RunBeforeSR", "true", NrPlacement::SourceOutput},
        ManualCase {"DeferredDLSS", "true", NrPlacement::SourceOutput} }) {
        CSimpleIniA ini;
        ini.SetValue("DlssNr", "LegacyGenshinScene", "true");
        ini.SetValue("DlssNr", "GenshinPresentPipeline", test.scene);
        if (test.competing) ini.SetValue("DlssNr", test.competing, "true");
        PlacementConfig manual;
        manual.Load(ini);
        Check(!UseLegacyGenshinScene(manual, genshin, false), "ambiguous or contradictory hand-edited settings fail closed");
        Check(manual.Selected(genshin) == test.expected, "legacy opt-in cannot override normal placement precedence");
    }
}
int main(int argc, char** argv){
    using Setting=FramePipeline::ObservedSetting<CustomOptional<bool>,bool>;
    Setting value(false);
    Check(!value.ReadObserved() && !value.ObservedValue(),"unset false default publication");
    value.set_from_config(true);Check(value.ReadObserved()==true && value.value_for_config()==true,"INI load publishes and preserves save semantics");
    value.set_from_config(false);Check(value.ObservedValue(),"second config load cannot override user value");
    value.set_volatile_value(false);Check(value.ReadObserved()==false && value.value_for_config()==true,"volatile mutation publishes without changing saved value");
    value=true;Check(value.ObservedValue() && value.value_for_config()==true,"normal assignment clears volatile semantics");
    value=std::optional<bool>{false};Check(value.ReadObserved()==false && !value.value_for_config(),"optional false assignment saves auto default");
    value.reset();Check(!value.ReadObserved() && !value.ObservedValue(),"reset publishes unset with default");
    Setting trueDefault(true);Check(!trueDefault.ReadObserved() && trueDefault.ObservedValue(),"unset true fallback is atomically encoded");
    value=trueDefault;Check(!value.ReadObserved() && value.ObservedValue(),"copy assignment publishes source fallback and presence");
    Setting copy(value);Check(copy.ObservedValue() && !copy.ReadObserved(),"copy constructor preserves publication");
    Setting moved(std::move(copy));Check(moved.ObservedValue(),"move construction preserves publication");
    using EnumSetting=FramePipeline::ObservedSetting<CustomOptional<Choice>,Choice>;
    EnumSetting choice(Choice::Off);choice=Choice::Other;
    Check(choice.ReadObserved()==Choice::Other && choice.ObservedValue()==Choice::Other,"enum setting publication");
    choice.reset();Check(!choice.ReadObserved() && choice.ObservedValue()==Choice::Off,"enum reset publication");
    std::atomic<bool> start{false},finished{false},valid{true};
    std::thread reader([&]{while(!start.load(std::memory_order_acquire)){}
        do {auto snapshot=choice.ReadObserved();if(snapshot && *snapshot!=Choice::On && *snapshot!=Choice::Other)valid=false;
            const auto effective=choice.ObservedValue();if(effective!=Choice::Off && effective!=Choice::On && effective!=Choice::Other)valid=false;
        }while(!finished.load(std::memory_order_acquire));});
    start.store(true,std::memory_order_release);
    for(unsigned i=0;i<50000;++i){choice=Choice::On;choice.set_volatile_value(Choice::Other);choice.reset();}
    finished.store(true,std::memory_order_release);reader.join();
    Check(valid.load() && !choice.ReadObserved() && choice.ObservedValue()==Choice::Off,"150000 mutations with concurrent snapshot reader preserve valid publications");
    using FilterSetting=FramePipeline::ObservedSetting<CustomOptional<bool,SoftDefault>,bool>;
    FilterSetting filter(false);
    Check(HoYoShade::ResolveEnabled(filter.ReadObserved(),1) && !filter.value_for_config(),"auto BeforeSR enables without changing saved auto");
    Check(!HoYoShade::ResolveEnabled(filter.ReadObserved(),2) && !HoYoShade::ResolveEnabled(filter.ReadObserved(),3),"other automatic placements retain disabled default");
    filter=false;
    Check(!HoYoShade::ResolveEnabled(filter.ReadObserved(),1) && filter.value_for_config()==false,"explicit off overrides BeforeSR and survives save");
    FilterSetting reloaded(false);reloaded.set_from_config(filter.value_for_config());
    Check(!HoYoShade::ResolveEnabled(reloaded.ReadObserved(),1),"saved off remains off after reload");
    filter=true;
    Check(HoYoShade::ResolveEnabled(filter.ReadObserved(),2) && filter.value_for_config()==true,"explicit on remains enabled at other placements");
    filter.reset();
    Check(HoYoShade::ResolveEnabled(filter.ReadObserved(),1) && !filter.value_for_config(),"reset restores automatic placement resolution");
    CheckPlacement();
    CheckLegacyScenePlacement();
    Check(argc == 4, "expect isolated copies of the three shipped game profiles");
    CheckShippedProfile(argv[1], GameRouting::Identity::Genshin);
    CheckShippedProfile(argv[2], GameRouting::Identity::StarRail);
    CheckShippedProfile(argv[3], GameRouting::Identity::ZenlessZoneZero);
    std::printf("Observed settings CPU: %u checks passed; legacy INI and concurrent observation\n",checks);
}
'''.replace('// BASE',base).replace('// INI_BOOL',parse_bool+format_bool).replace(
    '// PLACEMENT_MEMBERS', placement_members).replace('// PLACEMENT_LOAD', placement_load).replace(
    '// PLACEMENT_SAVE', placement_save)
for key, setting in [('FinishedPicture', 'DlssNrFinishedPicture'), ('GenshinPresentPipeline', 'DlssNrGenshinPresentPipeline')]:
    assert f'target.SetValue("DlssNr", "{key}", GetBoolValue(this->{setting}.explicit_value_for_config()).c_str());' in config_source
for expression in ('DlssNrLegacyGenshinScene.set_from_config(readBool("DlssNr", "LegacyGenshinScene"))',
                   'this->DlssNrLegacyGenshinScene.explicit_value_for_config()',
                   'target.SetValue("DlssNr", "LegacyGenshinScene", GetBoolValue(legacyScene).c_str());',
                   'target.Delete("DlssNr", "LegacyGenshinScene");'):
    assert expression in config_source, expression
assert 'DlssNrLegacyGenshinScene { false };' in config
for name in ('DlssNrEnabled','HoYoShadeEnabled','FGEnabled','FGInput','FGOutput'):
    assert any('FramePipeline::ObservedSetting<' in line and name+' ' in line for line in config.splitlines()), name
with tempfile.TemporaryDirectory(prefix='observed-settings-',dir=ROOT / 'build',ignore_cleanup_errors=True) as directory:
    out=Path(directory)
    (out / 'test.cpp').write_text(fixture,encoding='utf-8')
    command=(f'cl /nologo /std:c++20 /EHsc /W4 /WX /Od /I"{ROOT / "OptiScaler"}" /I"{ROOT / "external/simpleini"}" '
             f'/Fe:"{out / "test.exe"}" /Fo:"{out}/" "{out / "test.cpp"}"')
    batch=out / 'compile.cmd'
    batch.write_text('@echo off\ncall "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64\n'
                     'if errorlevel 1 exit /b %errorlevel%\n'+command+'\nexit /b %errorlevel%\n',encoding='utf-8',newline='\r\n')
    subprocess.run(['cmd.exe','/d','/c',str(batch)],cwd=out,check=True)
    profiles = []
    for game in ('genshin', 'star-rail', 'zenless-zone-zero'):
        copy = out / f'{game}.ini'
        shutil.copyfile(ROOT / 'configs' / game / 'OptiScaler.ini', copy)
        profiles.append(str(copy))
    subprocess.run([str(out / 'test.exe'), *profiles],cwd=out,check=True)
