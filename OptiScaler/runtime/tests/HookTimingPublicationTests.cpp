// SPDX-License-Identifier: GPL-3.0-or-later
#include "../HookCpuTiming.h"
#include "../SourcePresent.h"
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>

namespace {
struct Clock {inline static ULONGLONG now=1000;static ULONGLONG Now()noexcept{return now;}};
unsigned checks=0;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAILED: %s\n",why);std::abort();}}
}
int main() {
    using namespace HookCpuTiming;
    SetEnvironmentVariableW(L"OPTISCALER_HOOK_CPU_TIMING",nullptr);
    unsigned reports=0,workerReports=0;uint64_t lastCalls=0,consumedDrain=0;bool lastEnabled=false;
    unsigned commonReports=0, commonTailReports=0;
    auto emit=[&](DWORD tid,const char* item,const char* path,const Values& v,int64_t,unsigned,uint64_t,bool on){
        const std::string_view stage(item);
        if (stage=="ExecuteCommandLists" || stage=="Dx11ContextFlush" || stage=="InputHealthDebugLog") {
            Check(v[Calls]==1 && v[Samples]==1,"common audit lost a sampled call");
            if(stage=="ExecuteCommandLists")
                Check(std::string_view(path)=="tracking_off" && v[OriginalCalls]==1,"lost untracked native submit path");
            if(on) ++commonReports;
            else ++commonTailReports;
            return;
        }
        if(tid!=GetCurrentThreadId())++workerReports;
        ++reports;lastCalls=v[Calls];lastEnabled=on;};
    auto drain=[&](bool on){OnPresent<Clock>(on,emit);};
    auto work=[] {for(unsigned i=0;i<64;++i){Scope sample(Stage::ProviderEvaluate);}};
    drain(true);work();Clock::now=2000;drain(true);
    Check(reports==0,"full text dump repeated after only one second");
    Check(monitorEnd.load()==2000,"live monitor not published at one second");
    const auto epoch=monitorEpoch.load();
    Check(ConsumePresentDrain(consumedDrain,epoch) && consumedDrain==2000,"active consumer lost drain receipt");
    Check(!ConsumePresentDrain(consumedDrain,epoch),"consumer reused a drain receipt");
    const auto firstVersion=monitorVersion.load();
    work();Clock::now=3000;drain(true);
    Check(reports==0 && monitorVersion.load()>firstVersion,"text throttle stopped live monitor updates");
    Check(!ConsumePresentDrain(consumedDrain,epoch+1) && consumedDrain==2000,"wrong epoch consumed drain receipt");
    monitorVersion.fetch_add(1);
    Check(!ConsumePresentDrain(consumedDrain,epoch) && consumedDrain==2000,"in-progress publication consumed");
    monitorVersion.fetch_add(1);
    Check(ConsumePresentDrain(consumedDrain,epoch) && consumedDrain==3000,"consumer lost monitor-only drain");
    work();Clock::now=6000;drain(true);
    Check(reports==1 && lastCalls==192 && lastEnabled,"five-second cumulative report lost calls");
    work();Clock::now=7000;drain(true);
    Check(reports==1,"detailed text did not remain throttled");
    // Disable must drain accumulated values even inside the detail interval.
    Clock::now=7001;drain(false);
    Check(reports==2 && lastCalls==256 && !lastEnabled,"disable lost unreported tail");
    Check(!ConsumePresentDrain(consumedDrain,monitorEpoch.load()),"disabled consumer accepted drain receipt");
    Clock::now=8000;drain(false);Check(reports==2,"disabled monitor emitted another report");
    Clock::now=8001;drain(true);
    Check(monitorEnd.load()==8001 && reports==3 && lastEnabled,"new timing epoch not immediately reported");
    Check(!ConsumePresentDrain(consumedDrain,epoch),"old epoch accepted re-enabled drain");
    Check(ConsumePresentDrain(consumedDrain,monitorEpoch.load()) && consumedDrain==8001,"re-enabled consumer lost drain");
    std::thread worker(work);worker.join();Clock::now=9001;drain(true);
    Check(workerReports==0,"worker text emitted before detailed interval");
    Clock::now=10001;drain(true);
    Check(workerReports==0,"monitor consumption prematurely emitted worker row");
    Clock::now=13001;drain(true);
    Check(workerReports==1,"finished worker tail lost after earlier monitor-only drain");

    drain(false);
    const int mainSwapchain=0, nonMainSwapchain=0;
    const auto source=[&](bool realPresent, const void* chain, bool on) {
        SourcePresent::HookTimingScope timingOwner(realPresent && SourcePresent::IsMainDxgiChain(&mainSwapchain,chain));
        if (timingOwner.Owns()) drain(on);
    };
    Clock::now=14001;
    source(false,&mainSwapchain,true);
    source(true,&nonMainSwapchain,true);
    Check(!Enabled(),"TEST and non-main Present must not enable common timing");
    source(true,&mainSwapchain,true);
    Check(Enabled(),"main Present can enable common timing without a registered FG chain");
    {
        HookScope execute(Hook::ExecuteCommandLists);
        execute.ExecuteTracked(false);
        execute.Original([] {});
    }
    { Scope flush(Stage::Dx11ContextFlush); }
    { Scope input(Stage::InputHealthDebugLog); }
    Clock::now=19001;
    source(true,&mainSwapchain,true);
    Check(commonReports==3,"main Present did not drain all three common audit groups");
    source(true,&mainSwapchain,false);
    Check(!Enabled() && commonTailReports==3,"main Present propagates the disabled control and drains the tail");
    std::printf("Hook timing publication: %u checks; real production publisher with deterministic clock; no GPU\n",checks);
}
