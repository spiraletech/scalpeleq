#pragma once
#include "RootsAudioEngine.h"
#include "ExcaliburOrcaDecay.h"
namespace excalibur::orca {
class NativeDecay final : public prism::bands::v2::TrackDeltaSource {
 struct State {Territory processors; bool initialized=false, enabled=false; int remaining=0;};
 std::array<State,7> states_{};
 double sr_=48000.;int release_=480;
 public:
 void prepare(double sr) noexcept {sr_=std::isfinite(sr)&&sr>=8000&&sr<=384000?sr:48000.;release_=std::max(1,int(std::ceil(sr_*.010)));reset();}
 void reset() noexcept {for(auto& state:states_){state.initialized=false;state.enabled=false;state.remaining=0;}}
 void configure(int band,double lo,double hi,int domain,bool requested) noexcept {
  if(band<0||band>=7)return;
  auto& s=states_[static_cast<size_t>(band)];
  const Bounds b{lo,std::min(hi,std::min(20000.,sr_*.45))};
  const auto d=static_cast<Domain>(std::clamp(domain,0,2));
  requested=requested&&valid(b,sr_);
  if(requested){
   if(!s.initialized){
    s.initialized=s.processors.normal.prepare(sr_,b,d)&&s.processors.solo.prepare(sr_,b,d);
   } else {s.processors.normal.configure(b,d);s.processors.solo.configure(b,d);}
   s.enabled=s.initialized;
   s.remaining=s.enabled?release_:0;
  }else{
   s.enabled=false;
   if(s.remaining<=0)s.initialized=false;
  }
 }
 bool needsProcessing() const noexcept {for(const auto& s:states_)if(s.enabled||s.remaining>0)return true;return false;}
 void beginSample() noexcept override {}
 prism::bands::v2::TrackDelta delta(int band,const prism::bands::v2::Config&,double dm,double ds,double am,double as) noexcept override {
  if(band<0||band>=7)return {};
  auto& s=states_[static_cast<size_t>(band)];
  if(!s.initialized||(!s.enabled&&s.remaining<=0))return {};
  const auto a=s.processors.normal.delta({dm,ds},s.enabled);
  const auto b=s.processors.solo.delta({am,as},s.enabled);
  if(!s.enabled&&--s.remaining<=0)s.initialized=false;
  return {a.m,a.s,b.m,b.s};
 }
};
}
