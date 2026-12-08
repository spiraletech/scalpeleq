#pragma once
#include "../../RootsAudioEngine.h"
#include "lane.h"
#include <memory>
namespace orca {
// Experimental only. No policy inferred from past signal peaks.
struct Policy { bool permit=false; double boundDb=0; };
class NativeBridge final : public prism::bands::v2::TrackDeltaSource {
 std::array<std::unique_ptr<Lane>,7> lanes;
 std::array<Policy,7> policies{};
 const bool offline;
 uint64_t index=0;
 bool offlineFault=false; // audio-thread owned
public:
 explicit NativeBridge(double sr,bool isOffline):offline(isOffline){for(auto& l:lanes)l=std::make_unique<Lane>(sr);}
 static bool supportsTerritory(double lo,double hi) noexcept {return std::isfinite(lo)&&std::isfinite(hi)&&lo>=20&&hi<=20000&&lo<hi&&std::max(lo+5.,40.)<std::min(hi-5.,160.);}
 // Audio-side research authority only. Caller must supply a genuinely valid bound.
 void setPolicy(int b,Policy p) noexcept {if(b>=0&&b<7)policies[b]=p;}
 void configure(int b,double lo,double hi,int domain,bool enabled,bool present,bool muted,bool request) noexcept {
  if(b<0||b>=7)return;
  if(offlineFault)request=false;
  auto p=policies[b]; if(!std::isfinite(p.boundDb)||p.boundDb> -1){p.permit=false;p.boundDb=0;}bool armed=enabled&&present&&!muted&&request&&supportsTerritory(lo,hi);
  lanes[b]->configure({lo,hi,p.boundDb,domain,armed,p.permit});
 }
 void suspendAudio() noexcept {for(auto& l:lanes)l->suspendAudio();}
 void discontinuity() noexcept {for(auto& l:lanes)l->discontinuity();}
 bool needsProcessing() const noexcept {for(auto& l:lanes)if(l->needsProcessing())return true;return false;}
 void beginSample() noexcept override {if(offline&&!offlineFault&&(index&63u)==0){try{for(auto& l:lanes){l->service();l->poll();}}catch(...){offlineFault=true;suspendAudio();}}++index;}
 void beginBlock() noexcept {if(!offline)for(auto& l:lanes)l->poll();}
 size_t serviceWorker() {if(offline)return 0;size_t n=0;for(auto& l:lanes)n+=l->service();return n;}
 prism::bands::v2::TrackDelta delta(int b,const prism::bands::v2::Config&,double m,double s,double am,double as) noexcept override {
  if(b<0||b>=7)return {};
  auto d=lanes[b]->process(m,s,am,as);return {d.m,d.s,d.soloM,d.soloS};
 }
 void publish() noexcept {for(auto& l:lanes)l->publish();}
 bool readTelemetry(int b,Telemetry& t) noexcept {return b>=0&&b<7&&lanes[b]->readTelemetry(t);}
 Telemetry snapshotAudioOnly(int b)const noexcept{return b>=0&&b<7?lanes[b]->snapshot():Telemetry{};}
 uint64_t fftCallsWorkerOnly(int b)const noexcept{return lanes[b]->fftCallsWorkerOnly();}
 double wet(int b)const noexcept{return lanes[b]->lastWet();}
 uint64_t drops(int b)const noexcept{return lanes[b]->drops;}
};
}
