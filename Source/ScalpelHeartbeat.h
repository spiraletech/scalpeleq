#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace scalpel::heartbeat {
using Cells=std::array<float,97>;
struct Gate {
 double timeoutSeconds=.25;
 Cells prior{}, resonance{}; bool seen=false, frozen=false, active=false; std::uint64_t epoch=0,seq=0; int domain=0; double stamp=0;
 struct Output { Cells hit{}, resonance{}; bool hold=false; };
 Output tick(double now,bool freeze,bool valid,std::uint64_t e,std::uint64_t s,int d,double t,const Cells& v){
  Output o; if(freeze){frozen=true;o.hold=true;return o;}
  if(frozen){active=false;frozen=false;}
  bool fresh=valid&&std::isfinite(now)&&std::isfinite(t)&&now>=t&&now-t<=timeoutSeconds&&std::all_of(v.begin(),v.end(),[](float x){return std::isfinite(x);});
  if(!fresh){active=false;resonance={};return o;}
  if(seen&&(e<epoch||(e==epoch&&s<seq)||t<stamp)){active=false;resonance={};return o;}
  if(seen&&e==epoch&&s==seq){
   if(t!=stamp||d!=domain||now-stamp>timeoutSeconds){active=false;resonance={};return o;}
   if(active)o.resonance=resonance;
   return o;
  }
  bool rebase=!seen||!active||e!=epoch||d!=domain;
  for(std::size_t k=0;k<v.size();++k){resonance[k]=std::clamp(v[k],0.f,1.f);if(!rebase)o.hit[k]=std::clamp(4.f*(resonance[k]-prior[k]),0.f,1.f);}
  prior=resonance;epoch=e;seq=s;domain=d;stamp=t;seen=true;active=true;
  o.resonance=resonance;return o;
 }
};
}
