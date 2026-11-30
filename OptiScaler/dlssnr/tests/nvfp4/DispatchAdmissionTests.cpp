// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../PassProfiles.h"
#include "../../LayerResolution.h"
#include <array>
#include <cstdio>
#include <stdexcept>

namespace {
struct Device { unsigned releases=0; void Release(){++releases;} } gpu;
struct Resources {
    void *passScratch=nullptr,*passClampScratch=nullptr;
    std::array<void*,16> passFeature{};
    std::array<bool,16> passPendingSubmission{};
} g_nr;
Config cfg;
DlssNr::LayerResolution::Plan layerPlan;
unsigned effects=0,active=0,checks=0;
void Dispatch(unsigned requestedPasses) {
    auto* device=&gpu;
#include "../../../../build/common-core-tests/Nvfp4AdmissionProduction.inl"
    ++effects;active=effectivePasses;
}
void Check(bool value){++checks;if(!value)throw std::runtime_error("model admission changed resources or accepted an incomplete full model");}
void Run(unsigned count,bool accepted,unsigned expected=0){
    effects=active=gpu.releases=0;Dispatch(count);
    Check((effects==1)==accepted);Check(gpu.releases==(accepted?0u:1u));
    if(accepted)Check(active==expected);
}
}
int main(){try{
    cfg.DlssNrPreset=1u;Run(1,true,1);Run(3,true,1);
    cfg.DlssNrPreset=4u;Run(1,true,1);
    cfg.DlssNrPreset=1u;cfg.DlssNrPass2Preset=16u;
    Run(2,false);g_nr.passScratch=&gpu;Run(2,false);
    g_nr.passClampScratch=&gpu;Run(2,false);
    g_nr.passFeature[1]=&gpu;g_nr.passPendingSubmission[1]=true;Run(2,false);
    g_nr.passPendingSubmission[1]=false;Run(2,true,2);
    cfg.DlssNrPass3Preset=15u;Run(3,false);
    g_nr.passFeature[2]=&gpu;Run(3,true,3);
    g_nr.passPendingSubmission[2]=true;Run(3,false);
    cfg.DlssNrPass2Preset=1u;cfg.DlssNrPass3Preset=DlssNr::Fp8::ModelTwoDouble4k;Run(3,false);
    g_nr.passPendingSubmission[2]=false;Run(3,true,3);
    g_nr.passPendingSubmission[2]=true;
    cfg.DlssNrPass2Preset=1u;cfg.DlssNrPass3Preset=1u;Run(3,true,2);
    layerPlan.conversions=2;Run(3,false);
    g_nr.passPendingSubmission[2]=false;Run(3,true,3);
    std::printf("PASS production NVFP4/FP8 admission: %u checks; incomplete requests have no colour/guide/timer work\n",checks);return 0;
}catch(const std::exception& e){std::fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
