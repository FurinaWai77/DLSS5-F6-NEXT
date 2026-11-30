// SPDX-License-Identifier: GPL-3.0-or-later
#include <runtime/GuideDiagnostics.h>
#include <framegen/dlssg/PassiveFgGuideReceipt.h>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <set>
using namespace GuideDiagnostics;
int main(){try{
    unsigned checks=0;const auto check=[&](bool b){++checks;if(!b)throw std::runtime_error("observation invariant");};
    // Display state must not turn an unobserved/disabled lane into missing guides.
    Snapshot displayUnseen;
    auto displayState=Display::StateFor(Consumer::NrModel,displayUnseen,false);
    check(displayState==Display::State::Disabled);
    check(Display::ResourceState(displayState,displayUnseen.depth)==Display::Presence::Unobserved);
    displayState=Display::StateFor(Consumer::NrModel,displayUnseen,true);
    check(displayState==Display::State::Unobserved);
    check(Display::ResourceState(displayState,displayUnseen.motion)==Display::Presence::Unobserved);
    Snapshot displayRetained;displayRetained.stage=Stage::Completed;displayRetained.accepted=true;displayRetained.depth.present=true;
    displayState=Display::StateFor(Consumer::NrHistory,displayRetained,false);
    check(displayState==Display::State::Disabled&&!Display::Accepted(displayState,displayRetained));
    check(Display::ResourceState(displayState,displayRetained.depth)==Display::Presence::Unobserved);
    displayState=Display::StateFor(Consumer::Fg,displayRetained,false);
    check(displayState==Display::State::Observed&&Display::Accepted(displayState,displayRetained));
    check(Display::ResourceState(displayState,displayRetained.depth)==Display::Presence::Present);
    check(Display::ResourceState(displayState,displayRetained.motion)==Display::Presence::Missing);
    displayRetained.stage=Stage::Rejected;displayRetained.accepted=false;
    displayState=Display::StateFor(Consumer::NrModel,displayRetained,true);
    check(displayState==Display::State::Observed&&!Display::Accepted(displayState,displayRetained));
    check(Display::ResourceState(displayState,displayRetained.motion)==Display::Presence::Missing);
    check(Display::StateFor(Consumer::NrHistory,displayUnseen,true)==Display::State::Unobserved);
    check(Display::StateFor(Consumer::NrHistory,displayUnseen,true,false)==Display::State::Disabled);
    check(Display::StateFor(Consumer::NrHistory,displayRetained,true,false)==Display::State::Disabled);
    check(Display::StateFor(Consumer::Fg,displayRetained,true,false)==Display::State::Observed);
    check(Display::StateFor(Consumer::NrModel,displayRetained,true,false)==Display::State::Observed);
    unsigned constructed=0;
    const auto expensiveSnapshot=[&] { ++constructed; };
    ObserveConsumers(expensiveSnapshot);check(constructed==0);
    SetConsumerObservationDemand(true);ObserveConsumers(expensiveSnapshot);check(constructed==1);
    SetConsumerObservationDemand(false);ObserveConsumers(expensiveSnapshot);check(constructed==1);
    // Disabling full snapshots must not disable source cadence/SDK statistics.
    Snapshot a;a.source=10;a.epoch=10;a.feature=1;a.configuration=1;a.tick=100;a.stage=Stage::Received;
    a.Set(Field::DepthX,0,true,Origin::ApiDefault);a.Set(Field::ScaleX,0,false,Origin::Evaluate);
    Publish(Consumer::NrModel,a);View view;check(Read(view));check(view.lanes[0].latest.source==10);
    check(view.lanes[0].latest.fields[static_cast<unsigned>(Field::DepthX)].valid);
    check(!view.lanes[0].latest.fields[static_cast<unsigned>(Field::ScaleX)].valid);
    a.stage=Stage::Recorded;Publish(Consumer::NrModel,a);check(Read(view));check(view.lanes[0].completed.tick==0);
    a.stage=Stage::Submitted;Publish(Consumer::NrModel,a);check(Read(view));check(view.lanes[0].completed.tick==0);
    auto b=a;b.source=11;b.epoch=11;b.tick=110;b.stage=Stage::Received;Publish(Consumer::NrModel,b);
    a.stage=Stage::Completed;a.tick=120;Publish(Consumer::NrModel,a);check(Read(view));
    check(view.lanes[0].latest.source==11);check(view.lanes[0].completed.source==10);
    b.stage=Stage::Completed;b.tick=130;Publish(Consumer::NrModel,b);check(Read(view));check(view.lanes[0].completed.source==11);
    a.tick=140;Publish(Consumer::NrModel,a);check(Read(view));check(view.lanes[0].completed.source==11);
    check(view.lanes[1].observations==0&&view.lanes[2].observations==0);
    check(!Stale(b,1500)&&Stale(b,1800));check(Stale(Snapshot{},1800));
    for(unsigned i=0;i<200;++i){b.source=12+i;b.tick=200+i;Publish(Consumer::NrModel,b);}
    check(Read(view));check(view.eventCount<=512);check(view.lanes[0].latest.generatedIdentityKnown==false);
    check(view.lanes[0].latest.contributionKnown==false);
    Snapshot measured;measured.source=25;measured.epoch=25;measured.feature=8;measured.configuration=2;
    measured.tick=500;measured.stage=Stage::Completed;measured.contributionKnown=true;measured.contribution=.25f;measured.coverage=.9f;
    Publish(Consumer::NrHistory,measured);auto unmeasured=measured;unmeasured.contributionKnown=false;unmeasured.contribution=-1;
    Publish(Consumer::NrHistory,unmeasured);check(Read(view));check(view.lanes[1].completed.contributionKnown);
    check(view.lanes[1].completed.contribution==.25f&&view.lanes[1].completed.coverage==.9f);
    unmeasured.stage=Stage::Recorded;Publish(Consumer::NrHistory,unmeasured);check(Read(view));
    check(view.lanes[1].latest.stage==Stage::Completed);
    unmeasured.source=26;unmeasured.epoch=26;unmeasured.tick=510;Publish(Consumer::NrHistory,unmeasured);
    check(Read(view));check(!view.lanes[1].latest.contributionKnown);check(view.lanes[1].completed.source==25);
    const auto observations=view.lanes[2].observations;const auto completion=view.lanes[2].completed.tick;
    PresentReturned(0);PresentReturned(-2005270523);check(Read(view));
    check(view.lanes[2].observations==observations&&view.lanes[2].completed.tick==completion);
    check(!view.lanes[2].latest.generatedIdentityKnown);
    unsigned returns=0;for(const auto& e:view.events)if(e.presentReturned){
        ++returns;check(e.source==0&&e.picture==0&&e.providerFrame==0&&e.stage==Stage::Unknown&&e.resultKnown);}
    check(returns==2);
    const auto before=Now();
    Snapshot timed;timed.source=900;timed.epoch=900;timed.feature=90;timed.configuration=9;
    timed.tick=1;timed.stage=Stage::Received;Publish(Consumer::Fg,timed);
    const auto after=Now();check(Read(view));bool foundTimed=false;
    for(const auto& e:view.events)if(e.consumer==Consumer::Fg&&e.source==900){
        foundTimed=true;check(e.sourceTick==1&&e.tick>=before&&e.tick<=after);
    }
    check(foundTimed);check(view.lanes[2].latest.tick==1&&Stale(view.lanes[2].latest));
    check(!ConsumerObservationDemand().load());
    const auto ordinal=EvaluateEntered(FrameTrace::Api::D3D11,89,900);
    check(ordinal!=0);EvaluateReturned(FrameTrace::Api::D3D11,89,ordinal,-4);
    {EvaluationScope scope(FrameTrace::Api::D3D12,90,901);scope.Result(1);}
    {EvaluationScope scope(FrameTrace::Api::D3D12,90,901);}
    const auto countBefore=view.eventCount;
    {EvaluationScope scope(FrameTrace::Api::D3D12,91,902,false);}
    check(Read(view));check(view.eventCount==countBefore+6);
    unsigned entries=0,exits=0,unseen=0;std::set<uint64_t> sequences;
    for(const auto& e:view.events)if(e.sequence){
        check(sequences.insert(e.sequence).second);
        check(e.tickNs>0);
        check(!e.facts.generatedIdentityKnown&&!e.facts.displayIdentityKnown);
        if(e.facts.kind==FrameTrace::Kind::EvaluateEntered){++entries;check(!e.source&&e.facts.evaluateOrdinal>0);}
        if(e.facts.kind==FrameTrace::Kind::EvaluateReturned){++exits;if(!e.resultKnown)++unseen;}
    }
    check(entries==3&&exits==3&&unseen==1);
    // Contended diagnostics never block the source thread and explicitly make
    // the rate unknown rather than silently reporting an undercount as Hz.
    const auto drops=view.droppedEvents;
    {
        std::lock_guard held(Storage().mutex);
        std::thread writer([]{
            EvaluateEntered(FrameTrace::Api::D3D11,89,900);
            Snapshot s;Publish(Consumer::Fg,s);PresentReturned(0);
        });writer.join();
    }
    check(Read(view));check(view.droppedEvents==drops+3);check(!view.sourceRate.known);
    for(unsigned i=0;i<600;++i)PresentReturned(0);
    check(Read(view));check(view.eventCount==512);
    sequences.clear();uint64_t newest=0,oldest=UINT64_MAX;
    for(const auto& e:view.events){
        check(sequences.insert(e.sequence).second);
        if(e.sequence>newest)newest=e.sequence;if(e.sequence<oldest)oldest=e.sequence;
    }
    check(newest-oldest==511);
    // FPS readers use a numeric cache and cannot consume SDK counters or copy
    // the 512-entry string timeline on every overlay callback.
    Statistics statistics;
    FrameTrace::Facts sdk;sdk.kind=FrameTrace::Kind::SdkState;sdk.querySequence=100;
    sdk.queryBeginTick=1000;sdk.queryEndTick=2000;sdk.presentedInterval=7;sdk.queryIntervalKnown=true;
    Observe(Consumer::Fg,{},sdk,"actual query",true,0);
    check(ReadStatistics(statistics));
    check(statistics.querySequence==100&&statistics.beginNs==1000&&statistics.endNs==2000);
    check(statistics.presented==7&&statistics.intervalKnown&&statistics.sdkSucceeded);
    sdk.querySequence=99;sdk.presentedInterval=400;Observe(Consumer::Fg,{},sdk,"late older query",true,0);
    check(ReadStatistics(statistics)&&statistics.querySequence==100&&statistics.presented==7);
    const auto eventSequence=Storage().sequence;
    for(unsigned n=0;n<20;++n)check(ReadStatistics(statistics));
    check(Storage().sequence==eventSequence);
    sdk.querySequence=101;Observe(Consumer::Fg,{},sdk,"failed query",true,-1);
    check(ReadStatistics(statistics)&&!statistics.sdkSucceeded);
    check(CurrentEvaluation().ordinal==0);
    {EvaluationScope outer(FrameTrace::Api::D3D11,321,456);
        const auto parent=CurrentEvaluation();check(parent.ordinal!=0&&parent.feature==321);
        {EvaluationScope nested(FrameTrace::Api::D3D12,654,987,false);check(CurrentEvaluation().ordinal==0);}
        check(CurrentEvaluation().ordinal==parent.ordinal&&CurrentEvaluation().context==456);
    }
    check(CurrentEvaluation().ordinal==0);
    FrameTrace::SourceCadence cadence;
    cadence.Observe(FrameTrace::Api::D3D11,1,1000000000);
    check(!cadence.Read(1000000000).known);
    cadence.Observe(FrameTrace::Api::D3D11,1,1050000000);
    check(cadence.Read(1050000000).known&&cadence.Read(1050000000).hz==20);
    check(!cadence.Read(5000000000).known);
    cadence.Observe(FrameTrace::Api::D3D11,2,1100000000);
    check(!cadence.Read(1100000000).known);
    cadence.Observe(FrameTrace::Api::D3D11,2,1200000000);
    check(cadence.Read(1200000000).hz==10);
    cadence.Observe(FrameTrace::Api::D3D12,2,1300000000);
    check(!cadence.Read(1300000000).known);
    cadence.Observe(FrameTrace::Api::D3D12,2,1250000000);
    check(!cadence.Read(1250000000).known);
    cadence.Reset();check(!cadence.Read(1300000000).known);
    // Warm the stream longer than the old two-second publication interval,
    // then drop from 100 fps to 20 fps without changing its source identity.
    uint64_t tick=1000000000;
    for(unsigned i=0;i<300;++i,tick+=10000000)
        cadence.Observe(FrameTrace::Api::D3D11,1,tick);
    tick+=40000000;
    for(unsigned i=0;i<9;++i,tick+=50000000)
    {
        cadence.Observe(FrameTrace::Api::D3D11,1,tick);
        check(cadence.Read(tick).known&&cadence.Read(tick).lastNs==tick);
    }
    check(cadence.Read(tick).hz==20);

    // Passive generic DX11-w-DX12 -> DLSSG receipt invariants.
    {
        using namespace dlssg::passive_guide;
        const dlssg::InputOwner inputA{0x100, 0x200, 1, 1920, 1080, 5, 0, 0, 1920, 1080, 0, 0, 0, 0, 0};
        const dlssg::InputOwner inputB{0x100, 0x201, 2, 1920, 1080, 5, 0, 0, 1920, 1080, 0, 0, 0, 0, 0};
        auto inputFlipChanged = inputA;
        inputFlipChanged.flip = 1;
        auto inputScaleChanged = inputA;
        inputScaleChanged.depthScale = 1;
        inputScaleChanged.depthScaleBits = 0x3f800000u;

        const OwnerKey ownA{inputA, 0x300};
        const OwnerKey ownB{inputB, 0x300};
        const OwnerKey ownSwapChanged{inputA, 0x301};
        const OwnerKey ownFlipChanged{inputFlipChanged, 0x300};
        const OwnerKey ownScaleChanged{inputScaleChanged, 0x300};

        const GuideDiagnostics::Resource depthRes{true, 45, 1920, 1080, {0, 0, 1920, 1080}};
        const GuideDiagnostics::Resource mvRes{true, 10, 1920, 1080, {0, 0, 1920, 1080}};
        const GuideDiagnostics::Resource smallDepthRes{true, 45, 1280, 720, {0, 0, 1920, 1080}};
        const GuideDiagnostics::Resource overflowMvRes{true, 10, 1920, 1080, {UINT32_MAX, 0, 1, 1080}};

        // 1. Matching Velocity + Depth -> AcceptedPair; requires MarkRecordedPublished before CanSubmit; MarkSubmitted prevents reuse.
        SlotReceipt r;
        r.Begin(10, 55, 500, 12602, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 55, 12602, 4, 2, 0xABCD, ownA, 12602, mvRes, true, false, false, false, false));
        check(r.RecordTag(true, 55, 12602, 4, 2, 0xABCD, ownA, 12602, depthRes, true, true, true, false, true));
        check(r.Finish(10, 55, 12602, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        check(r.pairAccepted && r.depth.accepted && r.motion.accepted && r.depth.token == 12602);
        check(!r.CanSubmit(2, 0xABCD, 12602, 4, ownA)); // Not yet published as Recorded.
        r.MarkRecordedPublished();
        check(r.CanSubmit(2, 0xABCD, 12602, 4, ownA));
        check(r.DepthFlipRecorded() && !r.DepthFlipRequestedNotRecorded());
        check(r.DepthBoundsValid() && r.MotionBoundsValid());
        // Physical owner match still allows submission even if a later-frame config knob changes.
        check(r.CanSubmit(2, 0xABCD, 12602, 4, ownFlipChanged));
        r.MarkSubmitted();
        check(!r.CanSubmit(2, 0xABCD, 12602, 4, ownA));

        // 2. Single-side only (Velocity only / Depth only / neither) -> Incomplete*, CanSubmit == false.
        r.Begin(11, 56, 501, 12603, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 56, 12603, 4, 2, 0xABCD, ownA, 12603, mvRes, true, false, false, false, false));
        check(r.Finish(11, 56, 12603, 4, 2, ownA) == FinalizeResult::IncompleteMissingDepth);
        r.MarkRecordedPublished();
        check(!r.pairAccepted && !r.recordedPublished && !r.CanSubmit(2, 0xABCD, 12603, 4, ownA));

        r.Begin(12, 57, 502, 12604, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(true, 57, 12604, 4, 2, 0xABCD, ownA, 12604, depthRes, true, false, false, false, false));
        check(r.Finish(12, 57, 12604, 4, 2, ownA) == FinalizeResult::IncompleteMissingMotion);
        check(!r.pairAccepted && !r.CanSubmit(2, 0xABCD, 12604, 4, ownA));

        r.Begin(13, 58, 503, 12605, 4, 2, 0xABCD, ownA);
        check(r.Finish(13, 58, 12605, 4, 2, ownA) == FinalizeResult::IncompleteNeither);
        check(!r.pairAccepted && !r.CanSubmit(2, 0xABCD, 12605, 4, ownA));

        // 3. Token mismatch between Velocity and Depth -> MismatchedPair.
        r.Begin(14, 59, 504, 12606, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 59, 12606, 4, 2, 0xABCD, ownA, 12606, mvRes, true, false, false, false, false));
        check(r.RecordTag(true, 59, 12606, 4, 2, 0xABCD, ownA, 12607, depthRes, true, false, false, false, false));
        check(r.Finish(14, 59, 12606, 4, 2, ownA) == FinalizeResult::MismatchedPair);
        check(!r.pairAccepted && !r.CanSubmit(2, 0xABCD, 12606, 4, ownA));

        // 4. Command list mismatch -> RecordTag returns false.
        r.Begin(15, 60, 505, 12607, 4, 2, 0xABCD, ownA);
        check(!r.RecordTag(false, 60, 12607, 4, 2, 0xABCE, ownA, 12607, mvRes, true, false, false, false, false));
        check(r.RecordTag(true, 60, 12607, 4, 2, 0xABCD, ownA, 12607, depthRes, true, false, false, false, false));
        check(r.Finish(15, 60, 12607, 4, 2, ownA) == FinalizeResult::IncompleteMissingMotion);

        // 5. Cross-frame or slot mismatch -> RecordTag returns false.
        r.Begin(16, 61, 506, 12608, 4, 2, 0xABCD, ownA);
        check(!r.RecordTag(false, 61, 12609, 4, 2, 0xABCD, ownA, 12608, mvRes, true, false, false, false, false));
        check(!r.RecordTag(false, 61, 12608, 4, 1, 0xABCD, ownA, 12608, mvRes, true, false, false, false, false));
        check(r.Finish(16, 61, 12608, 4, 2, ownA) == FinalizeResult::IncompleteNeither);

        // 6. Owner / generation / epoch change (reentry) -> InvalidatedReentry.
        r.Begin(17, 62, 507, 12609, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 62, 12609, 4, 2, 0xABCD, ownA, 12609, mvRes, true, false, false, false, false));
        check(!r.RecordTag(true, 62, 12609, 5, 2, 0xABCD, ownA, 12609, depthRes, true, false, false, false, false));
        check(!r.RecordTag(true, 62, 12609, 4, 2, 0xABCD, ownB, 12609, depthRes, true, false, false, false, false));
        check(r.Finish(17, 62, 12609, 4, 2, ownB) == FinalizeResult::InvalidatedReentry);
        check(!r.pairAccepted && !r.CanSubmit(2, 0xABCD, 12609, 4, ownA));

        // 7. Evaluate ordinal mismatch -> RecordTag false and Finish InvalidatedReentry.
        r.Begin(18, 63, 508, 12610, 4, 2, 0xABCD, ownA);
        check(!r.RecordTag(false, 64, 12610, 4, 2, 0xABCD, ownA, 12610, mvRes, true, false, false, false, false));
        check(r.Finish(18, 64, 12610, 4, 2, ownA) == FinalizeResult::InvalidatedReentry);

        // 8. Recording after Finish -> false; 9. CanSubmit rejects mismatched fields.
        r.Begin(19, 65, 509, 12611, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 65, 12611, 4, 2, 0xABCD, ownA, 12611, mvRes, true, false, false, false, false));
        check(r.RecordTag(true, 65, 12611, 4, 2, 0xABCD, ownA, 12611, depthRes, true, false, false, false, false));
        check(!r.RecordTag(true, 65, 12611, 4, 2, 0xABCD, ownA, 12611, depthRes, true, false, false, false, false));
        check(r.Finish(19, 65, 12611, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        r.MarkRecordedPublished();
        check(!r.RecordTag(true, 65, 12611, 4, 2, 0xABCD, ownA, 12611, depthRes, true, false, false, false, false));
        check(!r.CanSubmit(1, 0xABCD, 12611, 4, ownA));
        check(!r.CanSubmit(2, 0xABCE, 12611, 4, ownA));
        check(!r.CanSubmit(2, 0xABCD, 12612, 4, ownA));
        check(!r.CanSubmit(2, 0xABCD, 12611, 5, ownA));
        check(!r.CanSubmit(2, 0xABCD, 12611, 4, ownB));
        check(!r.CanSubmit(2, 0xABCD, 12611, 4, ownSwapChanged));

        // 10. Unrecorded flip (FlipResource failed / returned false) must NOT report flipped=true.
        r.Begin(20, 66, 510, 12612, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 66, 12612, 4, 2, 0xABCD, ownA, 12612, mvRes, true, false, false, true, true));
        check(r.RecordTag(true, 66, 12612, 4, 2, 0xABCD, ownA, 12612, depthRes, true, false, true, false, false));
        check(r.Finish(20, 66, 12612, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        check(!r.DepthFlipRecorded() && !r.MotionFlipRecorded() && !r.MotionYNegatedRecorded());
        check(r.DepthFlipRequestedNotRecorded() && r.MotionTransformRequestedNotRecorded());
        r.Begin(21, 67, 511, 12613, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 67, 12613, 4, 2, 0xABCD, ownA, 12613, mvRes, true, true, false, true, true));
        check(r.RecordTag(true, 67, 12613, 4, 2, 0xABCD, ownA, 12613, depthRes, true, true, true, false, false));
        check(r.Finish(21, 67, 12613, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        check(r.DepthFlipRecorded() && r.MotionFlipRecorded() && r.MotionYNegatedRecorded());
        check(!r.DepthFlipRequestedNotRecorded() && !r.MotionTransformRequestedNotRecorded());

        // 11. Out-of-bounds extent (1280x720 with 1920x1080 extent, overflow, or non-2D regionValid=false) -> BoundsValid false.
        r.Begin(22, 68, 512, 12614, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 68, 12614, 4, 2, 0xABCD, ownA, 12614, overflowMvRes, true, false, false, false, false));
        check(r.RecordTag(true, 68, 12614, 4, 2, 0xABCD, ownA, 12614, smallDepthRes, false, false, false, false, false));
        check(r.Finish(22, 68, 12614, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        check(!r.DepthBoundsValid() && !r.MotionBoundsValid());
        r.Begin(23, 69, 513, 12615, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 69, 12615, 4, 2, 0xABCD, ownA, 12615, mvRes, false, false, false, false, false));
        check(r.RecordTag(true, 69, 12615, 4, 2, 0xABCD, ownA, 12615, depthRes, true, false, false, false, false));
        check(r.Finish(23, 69, 12615, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        check(r.DepthBoundsValid() && !r.MotionBoundsValid());

        // 12. Demand closed after AcceptedPair before Recorded publish -> Invalidate() blocks CanSubmit.
        r.Begin(24, 70, 514, 12616, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 70, 12616, 4, 2, 0xABCD, ownA, 12616, mvRes, true, false, false, false, false));
        check(r.RecordTag(true, 70, 12616, 4, 2, 0xABCD, ownA, 12616, depthRes, true, false, false, false, false));
        check(r.Finish(24, 70, 12616, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        check(!r.CanSubmit(2, 0xABCD, 12616, 4, ownA));
        r.Invalidate();
        r.MarkRecordedPublished();
        check(!r.pairAccepted && !r.recordedPublished && !r.CanSubmit(2, 0xABCD, 12616, 4, ownA));

        // 13. Mid-scope flip / depthScale config change between tags -> second RecordTag fails & Finish invalidates.
        r.Begin(25, 71, 515, 12617, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 71, 12617, 4, 2, 0xABCD, ownA, 12617, mvRes, true, false, false, false, false));
        check(!r.RecordTag(true, 71, 12617, 4, 2, 0xABCD, ownFlipChanged, 12617, depthRes, true, false, false, false, false));
        check(!r.RecordTag(true, 71, 12617, 4, 2, 0xABCD, ownScaleChanged, 12617, depthRes, true, false, false, false, false));
        check(r.Finish(25, 71, 12617, 4, 2, ownFlipChanged) == FinalizeResult::InvalidatedReentry);
        check(!r.pairAccepted && !r.CanSubmit(2, 0xABCD, 12617, 4, ownA));

        // 14. Teardown drain submission uses frozen pre-deactivation epoch and drain queue against incremented current epoch.
        auto inputDeactivated = inputA;
        inputDeactivated.epoch = 2;
        const OwnerKey ownDeactivated{inputDeactivated, 0x300};
        r.Begin(26, 72, 516, 12618, 4, 2, 0xABCD, ownA);
        check(r.RecordTag(false, 72, 12618, 4, 2, 0xABCD, ownA, 12618, mvRes, true, false, false, false, false));
        check(r.RecordTag(true, 72, 12618, 4, 2, 0xABCD, ownA, 12618, depthRes, true, false, false, false, false));
        check(r.Finish(26, 72, 12618, 4, 2, ownA) == FinalizeResult::AcceptedPair);
        r.MarkRecordedPublished();
        check(!r.CanSubmit(2, 0xABCD, 12618, 4, ownDeactivated)); // normal path rejects incremented epoch
        check(!r.CanSubmitForTeardownDrain(2, 0xABCD, 12618, 4, ownDeactivated, 0x201, 1, 2)); // wrong queue
        check(!r.CanSubmitForTeardownDrain(2, 0xABCD, 12618, 4, ownDeactivated, 0x200, 2, 2)); // non-incremented epoch
        check(r.CanSubmitForTeardownDrain(2, 0xABCD, 12618, 4, ownDeactivated, 0x200, 1, 2));
        r.MarkSubmitted();
        check(!r.CanSubmitForTeardownDrain(2, 0xABCD, 12618, 4, ownDeactivated, 0x200, 1, 2));
    }

    // Late SetConstants acceptance merges onto Completed/Submitted/Recorded without downgrading Stage or altering tick.
    {
        Snapshot fg;
        fg.source = 700;
        fg.epoch = 5;
        fg.feature = 11;
        fg.configuration = 3;
        fg.tick = 4321;
        fg.stage = Stage::Submitted;
        fg.sdkConstantsKnown = false;
        Publish(Consumer::Fg, fg);
        fg.stage = Stage::Completed;
        fg.tick = 4321;
        Publish(Consumer::Fg, fg);

        Snapshot constUpdate = fg;
        constUpdate.scaleX = -0.0005f;
        constUpdate.scaleY = 0.000625f;
        constUpdate.jitterX = 0.125f;
        constUpdate.jitterY = -0.25f;
        constUpdate.depthInverted = true;
        UpdateAcceptedConstants(Consumer::Fg, constUpdate);

        View v;
        check(Read(v));
        check(v.lanes[2].latest.stage == Stage::Completed && v.lanes[2].latest.tick == 4321);
        check(v.lanes[2].latest.sdkConstantsKnown && v.lanes[2].latest.scaleX == -0.0005f &&
              v.lanes[2].latest.jitterY == -0.25f && v.lanes[2].latest.depthInverted);
        check(v.lanes[2].completed.stage == Stage::Completed && v.lanes[2].completed.tick == 4321);
        check(v.lanes[2].completed.sdkConstantsKnown && v.lanes[2].completed.scaleY == 0.000625f);

        // Mismatched configuration/source must be ignored.
        Snapshot wrongConfig = constUpdate;
        wrongConfig.configuration = 99;
        wrongConfig.scaleX = 9.0f;
        UpdateAcceptedConstants(Consumer::Fg, wrongConfig);
        check(Read(v));
        check(v.lanes[2].latest.scaleX == -0.0005f);
    }

    // Completed domain transitions while pipelined (configuration/feature changes).
    {
        Snapshot oldDone;
        oldDone.source = 2236;
        oldDone.epoch = 2236;
        oldDone.feature = 1;
        oldDone.configuration = 1;
        oldDone.tick = 1000;
        oldDone.stage = Stage::Completed;
        Publish(Consumer::NrModel, oldDone);

        Snapshot newPipe = oldDone;
        newPipe.source = 2237;
        newPipe.epoch = 2237;
        newPipe.configuration = 2;
        newPipe.tick = 1015;
        newPipe.stage = Stage::Submitted;
        Publish(Consumer::NrModel, newPipe);

        Snapshot newAhead = newPipe;
        newAhead.source = 2238;
        newAhead.epoch = 2238;
        newAhead.tick = 1030;
        newAhead.stage = Stage::Submitted;
        Publish(Consumer::NrModel, newAhead);

        // Pipelined completion of source 2237 after latest moved to 2238 in config 2 must update completed.
        auto newDone = newPipe;
        newDone.stage = Stage::Completed;
        Publish(Consumer::NrModel, newDone);

        View v;
        check(Read(v));
        check(v.lanes[0].completed.configuration == 2 && v.lanes[0].completed.source == 2237);
        check(v.lanes[0].latest.source == 2238 && v.lanes[0].latest.stage == Stage::Submitted);

        // Stale completion from obsolete domain must not overwrite the new domain's completed snapshot.
        auto staleOldDone = oldDone;
        staleOldDone.source = 2239;
        staleOldDone.epoch = 2239;
        staleOldDone.tick = 1050;
        Publish(Consumer::NrModel, staleOldDone);
        check(Read(v));
        check(v.lanes[0].completed.configuration == 2 && v.lanes[0].completed.source == 2237);

        // Same across a feature switch while pipelined.
        Snapshot featPipe = newAhead;
        featPipe.feature = 2;
        featPipe.source = 19;
        featPipe.epoch = 19;
        featPipe.tick = 1060;
        featPipe.stage = Stage::Submitted;
        Publish(Consumer::NrModel, featPipe);

        Snapshot featAhead = featPipe;
        featAhead.source = 20;
        featAhead.epoch = 20;
        featAhead.tick = 1070;
        Publish(Consumer::NrModel, featAhead);

        auto featDone = featPipe;
        featDone.stage = Stage::Completed;
        Publish(Consumer::NrModel, featDone);
        check(Read(v));
        check(v.lanes[0].completed.feature == 2 && v.lanes[0].completed.source == 19);

        // Out-of-order older source within the new feature must be rejected.
        auto olderFeatDone = featDone;
        olderFeatDone.source = 18;
        olderFeatDone.epoch = 18;
        olderFeatDone.tick = 1080;
        Publish(Consumer::NrModel, olderFeatDone);
        check(Read(v));
        check(v.lanes[0].completed.feature == 2 && v.lanes[0].completed.source == 19);
    }

    std::printf("GuideDiagnostics: %u checks passed\n",checks);return 0;
}catch(const std::exception& e){std::fprintf(stderr,"GuideDiagnostics: %s\n",e.what());return 1;}}
