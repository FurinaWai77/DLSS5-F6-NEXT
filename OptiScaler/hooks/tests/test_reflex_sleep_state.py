"""Run production D3D mode/Sleep/forget/cap blocks against a controlled driver."""
from pathlib import Path
import subprocess

root=Path(__file__).resolve().parents[3]
out=root/'build/reflex-sleep-state'
out.mkdir(parents=True,exist_ok=True)
source=(root/'OptiScaler/hooks/Reflex_Hooks.cpp').read_text(encoding='utf-8-sig')
native_source=(root/'OptiScaler/native/NativeLowLatency.cpp').read_text(encoding='utf-8-sig')
def function(name, source=source):
    start=source.index(name)
    opening=source.index('{',start)
    depth=1
    end=opening+1
    while depth:
        depth += (source[end]=='{')-(source[end]=='}')
        end+=1
    return source[start:end]
setter=function('NvAPI_Status ReflexHooks::hkNvAPI_D3D_SetSleepMode(')
vk_setter=function('NvAPI_Status ReflexHooks::hkNvAPI_Vulkan_SetSleepMode(')
note=function('void ReflexHooks::noteSleepDevice(')
forget=function('void ReflexHooks::forgetSleepDevice(')
blocked_policy=function('bool BlocksGameReflex()', native_source)
block_reported_mode=function('bool BlockReportedGameMode()')
blocked_mode=function('template<class Mode>\nvoid ApplyBlockedGameMode(')
refresh_game_mode=function('void ReflexHooks::refreshGameMode(')
cap_start=source.index('    bool submitted = false;',source.index('bool ReflexHooks::setFPSLimit('))
cap_end=source.index('    else if (auto* markerDev =',cap_start)
cap=source[cap_start:cap_end]
fixture=r'''
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
struct IUnknown { int identity; };
using HANDLE=void*;
using NvAPI_Status=int;
constexpr int NVAPI_OK=0;
constexpr int NVAPI_ERROR=-1;
struct NV_SET_SLEEP_MODE_PARAMS {
    unsigned version=0;
    bool bLowLatencyMode=false;
    unsigned minimumIntervalUs=0;
    bool bLowLatencyBoost=false, bUseMarkersToOptimize=false;
};
struct NV_VULKAN_SET_SLEEP_MODE_PARAMS {
    unsigned version=0;
    bool bLowLatencyMode=false, bLowLatencyBoost=false;
    unsigned long minimumIntervalUs=0;
};
struct GameQuirk { static constexpr int HitmanReflexHacks=1; };
enum class FGOutput { NoFG, DLSSG };
struct State {
    int gameQuirks=0;
    FGOutput activeFgOutput=FGOutput::NoFG;
    bool gameCalledSlInit=false, externalFrameGeneration=false;
    static State& Instance(){static State state;return state;}
};
struct Config {
    bool inputOff=false;
    bool BlocksGameLowLatency() const { return inputOff; }
    static Config* Instance(){static Config config;return &config;}
};
#define _ReturnAddress() nullptr
static bool XefgOutput(){return false;}
static auto ForOutput(NV_SET_SLEEP_MODE_PARAMS params){return params;}
namespace native::lowlatency {
    inline constexpr double kSleepModeRetryMs=1000.0;
    // INSERT_BLOCKED_POLICY
}
namespace fakenvapi {
    static bool isMain=false;
    static bool isUsingAsMainNvapi(){return isMain;}
}
static uint64_t clockTick=1000;
static uint64_t GetTickCount64(){return clockTick;}
static IUnknown* sentDevice=nullptr;
static NV_SET_SLEEP_MODE_PARAMS sentMode{};
static HANDLE sentVkDevice=nullptr;
static NV_VULKAN_SET_SLEEP_MODE_PARAMS sentVkMode{};
static unsigned calls=0,vkCalls=0,checks=0;
static NvAPI_Status driverResult=NVAPI_OK;
static std::function<void()> driverCallback;
static int Driver(IUnknown* device,NV_SET_SLEEP_MODE_PARAMS* params) {
    sentDevice=device;sentMode=*params;++calls;
    if(driverCallback)driverCallback();
    return driverResult;
}
static int VkDriver(HANDLE device,NV_VULKAN_SET_SLEEP_MODE_PARAMS* params) {
    sentVkDevice=device;sentVkMode=*params;++vkCalls;
    return driverResult;
}
static IUnknown* vkForwardDevice(){return nullptr;}
static int forwardVkSleepMode(IUnknown*,HANDLE device,NV_VULKAN_SET_SLEEP_MODE_PARAMS params){return VkDriver(device,&params);}
namespace nvapi_calls { static int NvAPI_D3D_SetSleepMode(IUnknown* d,NV_SET_SLEEP_MODE_PARAMS* p){return Driver(d,p);} }
namespace Timing {enum class Api{D3D};}
static void ForgetTimingDevice(Timing::Api,IUnknown*){}
// INSERT_BLOCKED_MODE
// INSERT_BLOCK_REPORTED_MODE
struct ReflexHooks {
    enum class GameSleepMode { Untracked, Original, Blocked };
    inline static std::recursive_mutex _sleepModeMutex;
    inline static std::mutex _sleepObservationMutex;
    inline static IUnknown* _lastSleepDev=nullptr;
    inline static IUnknown* _ownSleepDev=nullptr;
    inline static IUnknown* _observedSleepDev=nullptr;
    inline static NV_SET_SLEEP_MODE_PARAMS _lastSleepParams{};
    inline static HANDLE _lastVkSleepDev=nullptr;
    inline static NV_VULKAN_SET_SLEEP_MODE_PARAMS _lastVkSleepParams{};
    inline static std::atomic<GameSleepMode> _lastD3DBlocked=GameSleepMode::Untracked;
    inline static std::atomic<GameSleepMode> _lastVulkanBlocked=GameSleepMode::Untracked;
    inline static uint64_t _nextGameModeRetryAt=0;
    inline static std::array<std::atomic<IUnknown*>,1> _lastDev{};
    inline static std::thread::id _lastSetSleepThread{};
    inline static bool _ownCall=false,_gameCalledReflex=false,_gameCalledSetSleepMode=false;
    inline static std::atomic<unsigned> _minimumIntervalUs=0;
    inline static auto o_NvAPI_D3D_SetSleepMode=&Driver;
    inline static auto o_NvAPI_Vulkan_SetSleepMode=&VkDriver;
    static bool isGameCall(void*){return !_ownCall;}
    static bool gameCalledSetSleepMode(){return _gameCalledSetSleepMode;}
    static int hkNvAPI_D3D_SetSleepMode(IUnknown*,NV_SET_SLEEP_MODE_PARAMS*);
    static int hkNvAPI_Vulkan_SetSleepMode(HANDLE,NV_VULKAN_SET_SLEEP_MODE_PARAMS*);
    static void refreshGameMode(bool);
    static void noteSleepDevice(IUnknown*,bool);
    static void forgetSleepDevice(IUnknown*);
    static bool Cap(unsigned requestedIntervalUs) {
        std::scoped_lock lock(_sleepModeMutex);
        // INSERT_CAP
        return submitted&&result==NVAPI_OK;
    }
};
// INSERT_FUNCTIONS
static void Check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
static void CheckOffAndRestore(IUnknown* gameDevice,IUnknown* otherDevice) {
    using Mode=ReflexHooks::GameSleepMode;
    auto& inputOff=Config::Instance()->inputOff;
    auto& state=State::Instance();
    NV_SET_SLEEP_MODE_PARAMS mode{1,true,1200,true,true};
    inputOff=true;
    ReflexHooks::_minimumIntervalUs=2000;
    ReflexHooks::hkNvAPI_D3D_SetSleepMode(gameDevice,&mode);
    Check(sentDevice==gameDevice && !sentMode.bLowLatencyMode && !sentMode.bLowLatencyBoost &&
          !sentMode.bUseMarkersToOptimize && sentMode.minimumIntervalUs==2000 &&
          ReflexHooks::_lastD3DBlocked==Mode::Blocked,"D3D Off preserves cap and disables the game mode");
    Check(mode.bLowLatencyMode && mode.bLowLatencyBoost && mode.bUseMarkersToOptimize &&
          ReflexHooks::_lastSleepParams.minimumIntervalUs==1200,"Off preserves the original game request for replay");
    ReflexHooks::noteSleepDevice(otherDevice,false);
    const auto blockedCalls=calls;
    ReflexHooks::refreshGameMode(false);
    Check(calls==blockedCalls,"an already applied Off is not replayed");
    inputOff=false;
    ReflexHooks::refreshGameMode(false);
    Check(calls==blockedCalls+1 && sentDevice==gameDevice && sentMode.bLowLatencyMode && sentMode.bLowLatencyBoost &&
          sentMode.bUseMarkersToOptimize && sentMode.minimumIntervalUs==2000 && ReflexHooks::_lastD3DBlocked==Mode::Original,
          "restoration replays the original mode on its setter device, not the observed Sleep device");

    inputOff=true;
    driverResult=NVAPI_ERROR;
    const auto beforeFailure=calls;
    ReflexHooks::refreshGameMode(false);
    ReflexHooks::refreshGameMode(false);
    Check(calls==beforeFailure+1 && ReflexHooks::_lastD3DBlocked==Mode::Original,
          "a refused Off replay is not recorded as applied and is rate limited");
    driverResult=NVAPI_OK;
    clockTick+=static_cast<uint64_t>(native::lowlatency::kSleepModeRetryMs);
    ReflexHooks::refreshGameMode(false);
    Check(calls==beforeFailure+2 && !sentMode.bLowLatencyMode && ReflexHooks::_lastD3DBlocked==Mode::Blocked,
          "a later replay can apply Off after driver recovery");
    Check(ReflexHooks::Cap(2500) && !sentMode.bLowLatencyMode && sentMode.minimumIntervalUs==2500,
          "a cap update cannot re-enable a blocked game mode");
    ReflexHooks::forgetSleepDevice(gameDevice);
    const auto beforeForgetReplay=calls;
    inputOff=false;
    ReflexHooks::refreshGameMode(false);
    Check(calls==beforeForgetReplay && ReflexHooks::_lastD3DBlocked==Mode::Untracked,
          "a retired mode device cannot be restored");

    inputOff=true;
    state.activeFgOutput=FGOutput::DLSSG;
    ReflexHooks::hkNvAPI_D3D_SetSleepMode(gameDevice,&mode);
    Check(sentMode.bLowLatencyMode && sentMode.bLowLatencyBoost && ReflexHooks::_lastD3DBlocked==Mode::Original,
          "Off preserves the mode needed by FG");
    state.activeFgOutput=FGOutput::NoFG;
    state.gameCalledSlInit=true;
    const auto beforeStreamline=calls;
    ReflexHooks::refreshGameMode(false);
    Check(calls==beforeStreamline,"Off does not replay over the game's Streamline owner");
    state.gameCalledSlInit=false;

    NV_VULKAN_SET_SLEEP_MODE_PARAMS vkMode{1,true,true,3000};
    const auto beforeVk=vkCalls;
    ReflexHooks::hkNvAPI_Vulkan_SetSleepMode(otherDevice,&vkMode);
    Check(vkCalls==beforeVk+1 && sentVkDevice==otherDevice && !sentVkMode.bLowLatencyMode && !sentVkMode.bLowLatencyBoost &&
          sentVkMode.minimumIntervalUs==3000 && ReflexHooks::_lastVulkanBlocked==Mode::Blocked,
          "Vulkan Off preserves the larger game cap and records only the Vulkan owner");
    inputOff=false;
    ReflexHooks::refreshGameMode(true);
    Check(vkCalls==beforeVk+2 && sentVkDevice==otherDevice && sentVkMode.bLowLatencyMode && sentVkMode.bLowLatencyBoost &&
          sentVkMode.minimumIntervalUs==3000 && ReflexHooks::_lastVulkanBlocked==Mode::Original && calls==beforeStreamline,
          "Vulkan restoration does not touch the D3D owner");
}
int main(){try{
    IUnknown a{1},b{2};
    NV_SET_SLEEP_MODE_PARAMS mode{1,true,1000};
    ReflexHooks::hkNvAPI_D3D_SetSleepMode(&a,&mode);
    ReflexHooks::noteSleepDevice(&b,false);
    Check(ReflexHooks::Cap(2000),"valid mode owner receives cap");
    Check(sentDevice==&a&&sentMode.version==1&&sentMode.minimumIntervalUs==2000,
          "Sleep B never receives mode A");
    Check(ReflexHooks::_observedSleepDev==&b,"timing still observes the actual Sleep device");
    ReflexHooks::forgetSleepDevice(&a);const auto before=calls;
    ReflexHooks::noteSleepDevice(&b,false);
    Check(!ReflexHooks::Cap(3000)&&calls==before,"forget plus Sleep cannot grant a cap owner");
    Check(ReflexHooks::_lastSleepParams.version==0,"forget invalidates the entire mode contract");
    ReflexHooks::forgetSleepDevice(&b);
    Check(!ReflexHooks::_observedSleepDev,"forget clears timing observations");
    ReflexHooks::noteSleepDevice(&b,true);
    Check(!ReflexHooks::Cap(4000)&&calls==before,"own timing-only Sleep cannot send a version-zero mode");
    driverCallback=[&]{
        std::promise<void> completed;auto result=completed.get_future();
        std::thread callback([&]{ReflexHooks::noteSleepDevice(&b,false);completed.set_value();});
        const bool ready=result.wait_for(std::chrono::seconds(2))==std::future_status::ready;
        if(!ready){std::fputs("FAIL driver callback blocked on mode lock\n",stderr);std::exit(1);}
        callback.join();Check(ready,"cross-thread Sleep observation does not wait for external setter");
    };
    ReflexHooks::hkNvAPI_D3D_SetSleepMode(&a,&mode);driverCallback={};
    Check(ReflexHooks::_lastSleepDev==&a&&ReflexHooks::_observedSleepDev==&b,
          "callback cannot change the setter's device identity");
    CheckOffAndRestore(&a,&b);
    std::printf("PASS production Reflex sleep state: %u checks (controlled driver, CPU only)\n",checks);
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
'''
cpp=out/'fixture.cpp'
cpp.write_text(fixture.replace('// INSERT_CAP',cap).replace('// INSERT_BLOCKED_MODE',blocked_mode)
               .replace('// INSERT_BLOCKED_POLICY',blocked_policy).replace('// INSERT_BLOCK_REPORTED_MODE',block_reported_mode)
               .replace('// INSERT_FUNCTIONS','\n'.join((setter,vk_setter,note,forget,refresh_game_mode))),encoding='utf-8')
batch=out/'compile.cmd'
batch.write_text('@echo off\ncall "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64\nif errorlevel 1 exit /b %errorlevel%\n'+
    f'cl /nologo /std:c++20 /EHsc /W4 /WX /Od "{cpp}" /Fe:"{out / "ReflexSleepStateTests.exe"}"\nexit /b %errorlevel%\n',encoding='utf-8',newline='\r\n')
with (out/'compile.log').open('w',encoding='utf-8') as log:
    result=subprocess.run(['cmd.exe','/d','/c',str(batch)],cwd=out,stdout=log,stderr=subprocess.STDOUT)
if result.returncode:
    print((out/'compile.log').read_text(encoding='utf-8',errors='replace'))
    raise SystemExit(result.returncode)
subprocess.run([str(out/'ReflexSleepStateTests.exe')],cwd=out,check=True,timeout=15)
