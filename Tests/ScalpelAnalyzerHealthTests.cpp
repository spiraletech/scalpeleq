#include "../Source/ScalpelAnalyzerHealth.h"
#include <cassert>
#include <iostream>

int main() {
    scalpel::analysis::AnalyzerHealth stats;
    auto initial = stats.snapshot();
    assert(initial.acceptedSamples == 0 && initial.droppedSamples == 0);
    assert(initial.completedFftFrames == 0);

    stats.recordAudioBlock(512, 512);
    stats.recordAudioBlock(512, 384); // Full analyzer queue: lose 128 samples.
    stats.recordAudioBlock(128, 0);
    stats.recordAudioBlock(0, 0);
    stats.recordFftFrame();
    stats.recordFftFrame();

    auto result = stats.snapshot();
    assert(result.acceptedSamples == 896);
    assert(result.droppedSamples == 256);
    assert(result.completedFftFrames == 2);

    stats.reset();
    result = stats.snapshot();
    assert(result.acceptedSamples == 0 && result.droppedSamples == 0);
    assert(result.completedFftFrames == 0);
    // Actual production window tracker: first full window, hop, gaps,
    // terminal loss watermark, repeated discontinuities and session reset.
    using Tracker=scalpel::analysis::AnalyzerContinuity<4096,384>;
    Tracker tracker;
    int cases=0;
    for(int gap : {1,127,384,4096,65536})for(int prefix : {0,1,383,4095,4096,4480,8192}){
        tracker.reset();
        for(int i=0;i<prefix;++i){
            const auto e=tracker.accept(i);
            const bool expected=i>=4095&&(i-4095)%384==0;
            if(e.gap||e.ready!=expected)return 10;
        }
        const std::uint64_t start=static_cast<std::uint64_t>(prefix+gap);
        if(tracker.current(start))return 11;
        for(int i=0;i<4096+384;++i){
            const auto e=tracker.accept(start+i);
            const bool expected=i>=4095&&(i-4095)%384==0;
            if(e.gap!=(i==0)||e.ready!=expected||
                tracker.current(start)!=(i>=4095))return 12;
            if(e.ready&&tracker.first()!=start+static_cast<std::uint64_t>(i-4095))return 13;
        }
        if(tracker.current(start+4096+384))return 14;
        tracker.reset();
        if(tracker.current(0)||tracker.accept(0).ready)return 15;
        ++cases;
    }
    std::cout<<"PGA-P02B continuity "<<cases<<"/35 PASS\n";
    using scalpel::analysis::RoutingContext;
    using scalpel::analysis::RoutingValidity;
    scalpel::analysis::RoutingWindow<4096> routing;
    int routingCases=0;
    for(int p=0;p<3;++p)for(int m=0;m<3;++m)for(unsigned solo:{0u,1u,17u,127u})
    for(bool known:{false,true})for(bool transition:{false,true}){
        const auto a=RoutingContext::make(p,m,solo,known,transition,42);
        if(a.projection()!=p||a.master()!=m||a.soloMask()!=solo||a.known()!=known||
           a.transitioning()!=transition||a.revision()!=42)return 16;
        routing.reset();
        for(int i=0;i<4096;++i)routing.accept(a,false);
        const auto expected=transition?RoutingValidity::mixed:known?RoutingValidity::settled:RoutingValidity::unknown;
        if(routing.validity()!=expected||routing.latest().token!=a.token)return 17;
        const auto b=RoutingContext::make(p,m,solo,known,transition,43);
        routing.accept(b,false);
        if(routing.validity()!=RoutingValidity::mixed)return 18;
        for(int i=1;i<4096;++i)routing.accept(b,false);
        if(routing.validity()!=expected)return 19;
        routing.accept(b,true);
        if(routing.validity()!=RoutingValidity::mixed)return 20;
        routing.reset();
        if(routing.validity()!=RoutingValidity::unknown)return 21;
        ++routingCases;
    }
    std::cout<<"PGA-P02C routing "<<routingCases<<"/144 PASS\n";
    std::cout << "Scalpel analyzer transport counters PASS\n";
}
