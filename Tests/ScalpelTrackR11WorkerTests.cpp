// Live editor-independent native engine and worker lifecycle smoke.
// Timing observations are not hard real-time guarantees.
#include "../Source/Experimental/ScalpelTrackWorkerOwner.h"
#include <array>
#include <chrono>
#include <complex>
#include <iostream>
#include <vector>
#include <algorithm>
using namespace prism::bands::v2;
using Clock=std::chrono::steady_clock;
constexpr double pi=std::numbers::pi;
constexpr std::array<double,8> edges{20.,60.,160.,250.,500.,2000.,6000.,20000.};
bool run(int rate,int block){
    Engine engine(rate);
    for(int n=0;n<kNodes;++n){
        auto c=engine.get(n);c.hz=edges[n/2+n%2];c.domain=Domain::stereo;
        c.present=true;c.enabled=true;c.muted=false;c.comp=Compressor::off;c.phase=false;c.limit=0.;c.space=50.;
        engine.config(n,c);
    }
    engine.prepare(rate);engine.setSpace(50.);engine.setMono(false);
    implant::TrackWorkerOwner owner(rate,false);
    auto& track=owner.audioOnly();
    track.configure(1,60.,160.,0,true,true,false,true);
    std::vector<float> l(block),r(block);
    std::vector<double> durations;durations.reserve(2*rate/block+1);
    std::complex<double> dry55{},dry110{},wet55{},wet110{};
    const int count=2*rate/block;int fresh=0,observed=0,overruns=0;bool finite=true;
    const auto start=Clock::now();
    for(int b=0;b<count;++b){
        for(int i=0;i<block;++i){
            const double t=double(b*block+i)/rate;
            l[i]=r[i]=float(.12*std::sin(2*pi*55*t)+.18*std::sin(2*pi*110*t));
        }
        const auto before=Clock::now();
        track.beginBlock();
        engine.process(l.data(),r.data(),size_t(block),nullptr,&track);
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-before).count();
        durations.push_back(ms);overruns+=ms>1000.*block/rate;
        if(b>=count/2){
            ++observed;const auto q=track.snapshotAudioOnly(1);
            fresh+=q.fresh&&std::abs(q.fundamental-55.)<1.&&std::abs(q.center-110.)<2.&&q.nominalCutDb<-2.7;
            for(int i=0;i<block;++i){
                const double t=double(b*block+i)/rate;
                const double dry=.12*std::sin(2*pi*55*t)+.18*std::sin(2*pi*110*t);
                const auto a=std::polar(1.,-2*pi*55*t),h=std::polar(1.,-2*pi*110*t);
                dry55+=dry*a;dry110+=dry*h;wet55+=double(l[i])*a;wet110+=double(l[i])*h;
                finite &= std::isfinite(l[i])&&std::isfinite(r[i]);
            }
        }
        std::this_thread::sleep_until(start+std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(double((b+1)*block)/rate)));
    }
    const double f=20*std::log10(std::abs(wet55)/std::abs(dry55));
    const double h=20*std::log10(std::abs(wet110)/std::abs(dry110));
    std::sort(durations.begin(),durations.end());
    std::cout<<"TRACK live rate="<<rate<<" block="<<block<<" fresh="<<fresh<<'/'<<observed
             <<" fundamental_db="<<f<<" harmonic_db="<<h<<" p99_ms="<<durations[durations.size()*99/100]
             <<" max_ms="<<durations.back()<<" duration_overruns="<<overruns<<'\n';
    // These are deliberately live acoustic/freshness gates. Individual
    // processing duration overruns remain reported, not hidden by averaging.
    const bool active=finite&&fresh>=.9*observed&&std::abs(f)<.15&&h>=-3.1&&h<=-2.5;
    track.configure(1,60.,160.,0,true,true,false,false);
    // Disable must converge to exact no-delta, even if a queued result arrives.
    for(int n=0;n<rate/4;n+=block){
        std::fill(l.begin(),l.end(),.1f);std::fill(r.begin(),r.end(),.1f);
        track.beginBlock();engine.process(l.data(),r.data(),size_t(block),nullptr,&track);
    }
    const auto q=track.snapshotAudioOnly(1);
    const bool off=!q.fresh&&std::abs(q.nominalCutDb)<1.e-8;
    return active&&off; // owner joins here before freeing adapter/queues
}
int main(){
    // Recreate the owner at a different rate; no editor or display worker.
    const bool a=run(48000,256),b=run(192000,256);
    std::cout<<"TRACK R11 lifecycle "<<(int(a)+int(b))<<"/2 PASS\n";
    return a&&b?0:1;
}
