#pragma once
// Experimental adapter: owner must configure and service according to mode.
// Never use offline scheduling inside a live audio callback.
#include "../RootsAudioEngine.h"
#include "ScalpelTrackBridge.h"
#include <memory>
namespace implant {
// R14 detects sub/bass fundamentals from 20..80 Hz; arm state is independent.
// A center must fit inside the current territory with the detector guard.
inline bool supportsTerritory(double lo,double hi) noexcept {
    return std::isfinite(lo)&&std::isfinite(hi)&&std::max(lo+5.,2*fMin)<std::min(hi-5.,2*fMax);
}
class NativeTrack final:public prism::bands::v2::TrackDeltaSource {
 std::array<std::unique_ptr<Bridge>,7> lanes;
 const bool offline;
 uint64_t index=0;
public:
 explicit NativeTrack(double rate,bool isOffline):offline(isOffline){
    for(auto& x:lanes)x=std::make_unique<Bridge>(rate,0,false);
 }
 void configure(int band,double lo,double hi,int domain,bool enabled,bool present,bool muted,bool request) noexcept {
    if(band<0||band>=7)return;
    auto& x=*lanes[size_t(band)];x.route(domain);x.bounds(lo,hi);
    x.setEnabled(enabled&&present&&!muted&&request&&supportsTerritory(lo,hi));
 }
 void suspendAudio() noexcept {for(auto& x:lanes)x->suspendAudio();}
 bool needsProcessing() const noexcept {for(const auto& x:lanes)if(x->on||x->mix>0.)return true;return false;}
 void beginSample() noexcept override {
    if(offline&&(index&63u)==0)for(auto& x:lanes){x->service();x->poll();}
    ++index;
 }
 void beginBlock() noexcept {if(!offline)for(auto& x:lanes)x->poll();}
 size_t serviceWorker() noexcept {if(offline)return 0;size_t n=0;for(auto& x:lanes)n+=x->service();return n;}
 prism::bands::v2::TrackDelta delta(int band,const prism::bands::v2::Config&,double m,double s,double am,double as) noexcept override {
    double wm=m,ws=s,wam=am,was=as;
    lanes[size_t(band)]->process(wm,ws,m,s,&wam,&was);
    return {wm-m,ws-s,wam-am,was-as};
 }
 void publish() noexcept {for(auto& x:lanes)x->publish();}
 bool readTelemetry(int band,Telemetry& t) noexcept {return lanes[size_t(band)]->readTelemetry(t);}
 Telemetry snapshotAudioOnly(int band) const noexcept {return lanes[size_t(band)]->snapshot();}
};
}
