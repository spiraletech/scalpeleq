#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
namespace excalibur::orca {
struct Biquad {
 double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
 double tick(double x) noexcept { const double y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y; }
};
struct Coeff { double b0,b1,b2,a1,a2; Biquad make() const noexcept {return {b0,b1,b2,a1,a2};} };
struct Pair {double m=0,s=0;};
enum class Domain { stereo,mid,side };
struct Bounds {double lo=444,hi=2950; bool operator==(const Bounds&) const=default;};
inline bool valid(Bounds b,double sr) noexcept {return std::isfinite(sr)&&sr>=8000&&std::isfinite(b.lo)&&std::isfinite(b.hi)&&b.lo>=20&&b.hi<=std::min(20000.,sr*.45)&&b.hi>=b.lo*1.001;}
struct Kernel {
 struct Lane { Biquad detector,u1,u2,v1,v2; }; std::array<Lane,2> lanes{};
 double fast=0,slow=0,g=1,af=0,as=0,ag=0;
 void prepare(double sr,Bounds b) noexcept {
  const double l=std::tan(std::numbers::pi*b.lo/sr),h=std::tan(std::numbers::pi*b.hi/sr),B=h-l,W=l*h;
  const double d=1+B+W; const Coeff detector{B/d,0,-B/d,2*(W-1)/d,(1-B+W)/d};
  using C=std::complex<double>; const C p(-std::numbers::sqrt2/2,std::numbers::sqrt2/2);
  const C root=std::sqrt(B*B*p*p-4*W);
  const C s1=(B*p+root)/2.,s2=(B*p-root)/2.;
  const C z1=(1.+s1)/(1.-s1),z2=(1.+s2)/(1.-s2);
  // Denominator factors D_j(z) from each conjugate pair. Normalization
  // is exactly the product of the analog sections at the bilinear s=1.
  const double d1=std::norm(1.-s1),d2=std::norm(1.-s2);
  const Coeff a{B/d1,0,-B/d1,-2*z1.real(),std::norm(z1)};
  const Coeff u{B/d2,0,-B/d2,-2*z2.real(),std::norm(z2)};
  const Coeff v{(1+W)/d2,2*(W-1)/d2,(1+W)/d2,-2*z2.real(),std::norm(z2)};
  for(auto& lane:lanes)lane={detector.make(),a.make(),u.make(),a.make(),v.make()};
  fast=slow=0;g=1;
  af=std::exp(-1/(sr*std::max(.012,1/b.lo)));as=std::exp(-1/(sr*std::max(.120,4/b.lo)));ag=std::exp(-1/(sr*.012));
 }
 Pair delta(Pair x,Domain domain) noexcept {
  // Orthonormality not required: native M/S uses half-sum and half-difference.
  // Mean stereo L/R energy = M^2 + S^2. For individual domains use one lane.
  const double a=lanes[0].detector.tick(x.m),b=lanes[1].detector.tick(x.s);
  const double e=domain==Domain::mid?a*a:domain==Domain::side?b*b:a*a+b*b;
  fast=af*fast+(1-af)*e;slow=as*slow+(1-as)*e;
  const double ratio=std::sqrt((fast+1e-12)/(slow+1e-12));
  const double activity=std::clamp((.90-ratio)/.35,0.,1.)*std::clamp((10*std::log10(slow+1e-15)+85)/15,0.,1.);
  const double target=std::pow(10.,-6*activity/20.);g=ag*g+(1-ag)*target;
  const double u=g-1,v=std::numbers::sqrt2*(std::sqrt(g)-1);
  auto f=[&](int i,double in){auto& l=lanes[i];return u*l.u2.tick(l.u1.tick(in))+v*l.v2.tick(l.v1.tick(in));};
  const Pair d{f(0,x.m),f(1,x.s)};
  return {domain==Domain::side?0:d.m,domain==Domain::mid?0:d.s};
 }
};
// Two fixed kernels, no allocation. Retarget requests coalesce while fading.
// Host calls configure only from the audio thread, at block boundaries.
class Processor {
 double sr_=48000,wet_=0,step_=1./480; std::array<Kernel,2> k_{};
 Bounds active_{},pending_{},target_{}; Domain domain_=Domain::stereo,requested_=Domain::stereo,next_=Domain::stereo;
 int current_=0,pos_=0,length_=960;bool ready_=false,fade_=false;
 void start() noexcept {if(pending_==active_&&requested_==domain_)return;target_=pending_;next_=requested_;k_[1-current_].prepare(sr_,target_);fade_=true;pos_=0;}
 public:
 bool prepare(double sr,Bounds b,Domain d=Domain::stereo) noexcept {if(!valid(b,sr))return false;sr_=sr;step_=1/std::max(1.,sr*.010);length_=std::max(1,int(sr*.020));current_=0;pos_=0;fade_=false;active_=pending_=target_=b;domain_=requested_=next_=d;wet_=0;k_[0].prepare(sr,b);ready_=true;return true;}
 bool configure(Bounds b,Domain d) noexcept {if(!ready_||!valid(b,sr_))return false;pending_=b;requested_=d;if(!fade_)start();return true;}
 Pair delta(Pair x,bool enabled) noexcept {
  if(!ready_)return {};
  auto d=k_[current_].delta(x,domain_);
  if(fade_){const auto e=k_[1-current_].delta(x,next_);const double t=double(++pos_)/length_,w=t*t*(3-2*t);d={std::lerp(d.m,e.m,w),std::lerp(d.s,e.s,w)};if(pos_>=length_){current_=1-current_;active_=target_;domain_=next_;fade_=false;start();}}
  wet_=std::clamp(wet_+(enabled?step_:-step_),0.,1.);return {wet_*d.m,wet_*d.s};
 }
 bool settled() const noexcept {return !fade_;}
 double control() const noexcept {return k_[current_].g;}
};
struct Territory { Processor normal,solo; };
using SevenTerritories=std::array<Territory,7>;
} // namespace excalibur::orca
