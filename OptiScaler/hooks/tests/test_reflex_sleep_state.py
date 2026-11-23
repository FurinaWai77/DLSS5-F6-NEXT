"""Run production D3D mode/Sleep/forget/cap blocks against a controlled driver."""
from pathlib import Path
import subprocess

root=Path(__file__).resolve().parents[3]
out=root/'build/reflex-sleep-state'
out.mkdir(parents=True,exist_ok=True)
source=(root/'OptiScaler/hooks/Reflex_Hooks.cpp').read_text(encoding='utf-8-sig')
def function(name):
    start=source.index(name)
    opening=source.index('{',start)
    depth=1
    end=opening+1
    while depth:
        depth += (source[end]=='{')-(source[end]=='}')
        end+=1
    return source[start:end]
setter=function('NvAPI_Status ReflexHooks::hkNvAPI_D3D_SetSleepMode(')
note=function('void ReflexHooks::noteSleepDevice(')
forget=function('void ReflexHooks::forgetSleepDevice(')
cap_start=source.index('    bool submitted = false;',source.index('bool ReflexHooks::setFPSLimit('))
cap_end=source.index('    else if (auto* markerDev =',cap_start)
cap=source[cap_start:cap_end]
fixture=r'''
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
struct IUnknown { int identity; };
using NvAPI_Status=int;
constexpr int NVAPI_OK=0;
struct NV_SET_SLEEP_MODE_PARAMS { unsigned version=0; bool bLowLatencyMode=false; unsigned minimumIntervalUs=0; };
struct GameQuirk { static constexpr int HitmanReflexHacks=1; };
struct State { int gameQuirks=0; static State& Instance(){static State state;return state;} };
#define _ReturnAddress() nullptr
static bool isGameCall(void*){return false;}
static bool XefgOutput(){return false;}
static auto ForOutput(NV_SET_SLEEP_MODE_PARAMS params){return params;}
static IUnknown* sentDevice=nullptr;
static NV_SET_SLEEP_MODE_PARAMS sentMode{};
static unsigned calls=0,checks=0;
static std::function<void()> driverCallback;
static int Driver(IUnknown* device,NV_SET_SLEEP_MODE_PARAMS* params) {
    sentDevice=device;sentMode=*params;++calls;
    if(driverCallback)driverCallback();
    return NVAPI_OK;
}
namespace nvapi_calls { static int NvAPI_D3D_SetSleepMode(IUnknown* d,NV_SET_SLEEP_MODE_PARAMS* p){return Driver(d,p);} }
namespace Timing {enum class Api{D3D};}
static void ForgetTimingDevice(Timing::Api,IUnknown*){}
struct ReflexHooks {
    inline static std::recursive_mutex _sleepModeMutex;
    inline static std::mutex _sleepObservationMutex;
    inline static IUnknown* _lastSleepDev=nullptr;
    inline static IUnknown* _ownSleepDev=nullptr;
    inline static IUnknown* _observedSleepDev=nullptr;
    inline static NV_SET_SLEEP_MODE_PARAMS _lastSleepParams{};
    inline static std::array<std::atomic<IUnknown*>,1> _lastDev{};
    inline static std::thread::id _lastSetSleepThread{};
    inline static bool _ownCall=false,_gameCalledReflex=false,_gameCalledSetSleepMode=false;
    inline static std::atomic<unsigned> _minimumIntervalUs=0;
    inline static auto o_NvAPI_D3D_SetSleepMode=&Driver;
    static int hkNvAPI_D3D_SetSleepMode(IUnknown*,NV_SET_SLEEP_MODE_PARAMS*);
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
    std::printf("PASS production Reflex sleep state: %u checks (controlled driver, CPU only)\n",checks);
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
'''
cpp=out/'fixture.cpp'
cpp.write_text(fixture.replace('// INSERT_CAP',cap).replace('// INSERT_FUNCTIONS','\n'.join((setter,note,forget))),encoding='utf-8')
batch=out/'compile.cmd'
batch.write_text('@echo off\ncall "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64\nif errorlevel 1 exit /b %errorlevel%\n'+
    f'cl /nologo /std:c++20 /EHsc /W3 /Od "{cpp}" /Fe:"{out / "ReflexSleepStateTests.exe"}"\nexit /b %errorlevel%\n',encoding='utf-8',newline='\r\n')
with (out/'compile.log').open('w',encoding='utf-8') as log:
    result=subprocess.run(['cmd.exe','/d','/c',str(batch)],cwd=out,stdout=log,stderr=subprocess.STDOUT)
if result.returncode:
    print((out/'compile.log').read_text(encoding='utf-8',errors='replace'))
    raise SystemExit(result.returncode)
subprocess.run([str(out/'ReflexSleepStateTests.exe')],cwd=out,check=True,timeout=15)
