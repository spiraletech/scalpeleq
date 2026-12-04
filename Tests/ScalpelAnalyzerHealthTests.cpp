#include "../Source/ScalpelAnalyzerHealth.h"
#include <cassert>
#include <iostream>
#include <deque>
#include <thread>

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
    // A continuously moving geometry can animate its genuine post-DSP trace
    // without claiming a settled-layout measurement or accepting another SOLO.
    routing.reset();
    for(int i=0;i<8192;++i){
        const auto c=RoutingContext::make(0,0,4,true,false,1+i/64);
        routing.accept(c,false);
        if(i>=4095){
            if(routing.validity()!=RoutingValidity::mixed||!routing.continuousLayoutMotion())return 35;
            scalpel::analysis::AnalyzerFrameContext f;
            f.current=true;f.routing=c;f.validity=routing.validity();f.continuousLayoutMotion=routing.continuousLayoutMotion();
            if(!scalpel::analysis::analyzerDisplayCompatible(f,4)||scalpel::analysis::analyzerDisplayCompatible(f,0))return 36;
        }
    }
    routing.accept(RoutingContext::make(0,0,0,true,false,200),false);
    if(routing.continuousLayoutMotion())return 37;
    routing.accept(RoutingContext::make(0,0,4,true,true,201),false);
    if(routing.continuousLayoutMotion())return 38;
    std::cout<<"PGA-P02C routing "<<routingCases<<"/144 PASS\n";
    using Queue=scalpel::analysis::CompactAnalyzerTransport<64,8>;
    static_assert(Queue::payloadBytes==768);
    Queue queue;
    struct Expected{std::uint64_t first,token;int count;};
    int compactCases=0;
    for(int seed=0;seed<64;++seed){
        queue.reset();
        std::deque<Expected> expected;
        std::uint64_t position=0,loss=0;
        unsigned rng=static_cast<unsigned>(seed+1);
        int used=0;
        bool valid=true;
        auto drain=[&](){
            int n=0;
            Expected e{};
            if(!expected.empty())e=expected.front();
            const bool did=queue.consume([&](float l,float r,std::uint64_t p,RoutingContext c){
                if(expected.empty()||p!=e.first+static_cast<unsigned>(n)||c.token!=e.token||
                   l!=static_cast<float>(p)||r!=-l)valid=false;
                ++n;
            });
            if(did!=!expected.empty())valid=false;
            if(did&&!expected.empty()){
                if(n!=e.count)valid=false;
                used-=e.count;expected.pop_front();
            }
        };
        for(int step=0;step<1024;++step){
            rng=rng*1664525u+1013904223u;
            if((rng>>24)%5<2){drain();continue;}
            const int n=1+static_cast<int>((rng>>16)%80);
            std::array<float,80> l{},r{};
            for(int i=0;i<n;++i){l[i]=static_cast<float>(position+i);r[i]=-l[i];}
            const auto c=RoutingContext::make(step%3,0,step%128,true,false,step+1);
            const int want=expected.size()<8?std::min(n,64-used):0;
            const int got=queue.push(l.data(),r.data(),n,c);
            if(got!=want)return 22;
            if(got){expected.push_back({position,c.token,got});used+=got;}
            position+=n;if(got<n)loss=position;
            if(queue.lossEnd()!=loss||!valid)return 23;
        }
        while(!expected.empty())drain();
        drain();if(!valid||used!=0||queue.lossEnd()!=loss)return 24;
        ++compactCases;
    }
    // Force descriptor exhaustion independently of sample capacity.
    queue.reset();
    float one=1.f;
    for(int i=0;i<8;++i)if(queue.push(&one,&one,1,{})!=1)return 25;
    if(queue.push(&one,&one,1,{})!=0||queue.lossEnd()!=9)return 26;
    queue.reset();
    if(queue.lossEnd()!=0||queue.consume([](float,float,std::uint64_t,RoutingContext){}))return 27;
    // Concurrent producer/consumer, verify payload identity and total accepted
    // samples. Dropped positions remain observable and never renumbered.
    std::atomic<bool> done{false};
    std::uint64_t accepted=0,received=0,previous=0;
    bool valid=true,seen=false;
    std::thread producer([&]{
        for(std::uint64_t i=0;i<100000;++i){
            const float value=static_cast<float>(i);
            accepted+=queue.push(&value,&value,1,RoutingContext{i});
        }
        done.store(true,std::memory_order_release);
    });
    auto read=[&](){return queue.consume([&](float l,float r,std::uint64_t p,RoutingContext c){
        if((seen&&p<=previous)||l!=static_cast<float>(p)||r!=l||c.token!=p)valid=false;
        previous=p;seen=true;++received;
    });};
    while(!done.load(std::memory_order_acquire)){if(!read())std::this_thread::yield();}
    while(read()){}
    producer.join();
    if(!valid||received!=accepted||received==0)return 28;
    std::cout<<"PGA-P02D compact "<<compactCases<<"/64 PASS; descriptor exhaustion and concurrency PASS\n";
    using scalpel::analysis::AnalyzerFrameContext;
    using scalpel::analysis::analyzerDisplayCompatible;
    int displayCases=0;
    for(bool current:{false,true})
    for(auto validity:{RoutingValidity::unknown,RoutingValidity::mixed,RoutingValidity::settled})
    for(bool transition:{false,true})
    for(unsigned captured:{0u,1u,3u,127u})
    for(unsigned requested:{0u,1u,3u,127u}){
        AnalyzerFrameContext f{0,RoutingContext::make(0,0,captured,
            validity!=RoutingValidity::unknown,transition,1),validity,current};
        const bool expected=current&&!transition&&captured==requested&&
            (validity==RoutingValidity::settled||(validity==RoutingValidity::unknown&&requested==0));
        if(analyzerDisplayCompatible(f,requested)!=expected)return 29;
        ++displayCases;
    }
    std::cout<<"PGA-P02E display compatibility "<<displayCases<<"/192 PASS\n";
    using scalpel::analysis::AnalyzerLayout;
    using scalpel::analysis::AnalyzerLayoutPublication;
    AnalyzerLayoutPublication layouts;
    AnalyzerLayout value{},copy{};
    int layoutCases=0;
    for(std::uint64_t rev=1;rev<=256;++rev){
        for(unsigned i=0;i<14;++i)value.bounds[i]=static_cast<float>(rev*16+i);
        value.topology=static_cast<unsigned>(rev);
        layouts.publish(rev,value);
        if(!layouts.read(rev,copy)||copy!=value||layouts.read(rev-1,copy)||layouts.read(rev+1,copy))return 30;
        ++layoutCases;
    }
    layouts.reset();
    if(layouts.read(256,copy)||layouts.read(0,copy))return 31;
    std::atomic<bool> layoutDone{false};
    std::thread layoutProducer([&]{
        AnalyzerLayout next;
        for(std::uint64_t rev=1;rev<=10000;++rev){
            next.topology=static_cast<unsigned>(rev);
            for(unsigned i=0;i<14;++i)next.bounds[i]=static_cast<float>(rev*16+i);
            layouts.publish(rev,next);
        }
        layoutDone.store(true,std::memory_order_release);
    });
    bool layoutValid=true;
    for(std::uint64_t rev=1;!layoutDone.load(std::memory_order_acquire);rev=rev%10000+1){
        if(layouts.read(rev,copy)){
            if(copy.topology!=rev)layoutValid=false;
            for(unsigned i=0;i<14;++i)if(copy.bounds[i]!=static_cast<float>(rev*16+i))layoutValid=false;
        }
    }
    layoutProducer.join();
    if(!layoutValid||!layouts.read(10000,copy)||copy.topology!=10000)return 32;
    std::cout<<"PGA-P02F layout "<<layoutCases<<"/256 PASS; concurrent publication PASS\n";
    std::cout << "Scalpel analyzer transport counters PASS\n";
}
