#pragma once
#include <array>
#include <algorithm>
#include <complex>
#include <cmath>
#include <numbers>

namespace excalibur::precision {
enum class Shape {classic,precise,steep,surgical};
// Butterworth shelf prototype transformed to a peaking filter, then bilinear.
// Order 1 is the conventional RBJ bell. Orders 2..4 have steeper shoulders.
struct Section { double b0=1,b1=0,b2=0,a1=0,a2=0; };
struct Bell { std::array<Section,4> sections{}; int order=1; };
using Complex=std::complex<double>;
inline bool designBell(double sr,double hz,double q,double db,Shape shape,Bell& out) noexcept {
 if(!std::isfinite(sr)||sr<8000||!std::isfinite(hz)||hz<20||hz>20000||hz>sr*.45||!std::isfinite(q)||q<.3||q>96||!std::isfinite(db)||std::abs(db)>40||int(shape)<0||int(shape)>3)return false;
 Bell next; const int n=int(shape)+1; next.order=n;
 if(db==0){out=next;return true;}
 if(n==1){const double w=2*std::numbers::pi*hz/sr,a=std::pow(10.,db/40.),alpha=std::sin(w)/(2*q),norm=1./(1.+alpha/a);next.sections[0]={(1.+alpha*a)*norm,-2.*std::cos(w)*norm,(1.-alpha*a)*norm,-2.*std::cos(w)*norm,(1.-alpha/a)*norm};out=next;return true;}
 const double w=std::tan(std::numbers::pi*hz/sr), bw=w/q;
 const double rz=std::pow(10.,db/(40.*n)),rp=1./rz;
 auto roots=[&](Complex p){const Complex a=bw*p;const Complex d=std::sqrt(a*a-4*w*w);const Complex x=(a+(std::abs(a+d)>=std::abs(a-d)?d:-d))*.5;const Complex y=w*w/x;return std::array<Complex,2>{(1.+x)/(1.-x),(1.+y)/(1.-y)};};
 auto add=[&](int i,Complex z1,Complex z2,Complex p1,Complex p2){
  auto& s=next.sections[i];s.a1=-(p1+p2).real();s.a2=(p1*p2).real();const double u=-(z1+z2).real(),v=(z1*z2).real();
  // Normalize at DC or Nyquist, whichever is farther from the bell.
  const double sign=hz<sr*.25?-1.:1.;const double k=(1+sign*s.a1+s.a2)/(1+sign*u+v);
  s.b0=k;s.b1=k*u;s.b2=k*v;
  return std::abs(p1)<1&&std::abs(p2)<1&&std::isfinite(k);
 };
 int i=0;
 for(int k=0;k<n/2;k++){
  const Complex p=std::polar(1.,std::numbers::pi*(.5+(2.*k+1)/(2.*n)));
  const auto z=roots(p*rz),a=roots(p*rp);
  for(int j=0;j<2;j++)if(!add(i++,z[j],std::conj(z[j]),a[j],std::conj(a[j])))return false;
 }
 if(n%2){const auto z=roots(-rz),a=roots(-rp);if(!add(i++,z[0],z[1],a[0],a[1]))return false;}
 out=next;return true;
}
inline double responseDb(const Bell& b,double sr,double hz) noexcept {
 const Complex z=std::polar(1.,-2*std::numbers::pi*hz/sr),z2=z*z;
 double db=0;for(int i=0;i<b.order;i++){const auto& s=b.sections[i];db+=20*std::log10(std::abs((s.b0+s.b1*z+s.b2*z2)/(1.+s.a1*z+s.a2*z2)));}return db;
}
// Fixed state; design outside sample loop. Live redesign/crossfade is native integration work.
class BellState {std::array<double,4> z1{},z2{};public:
 void reset() noexcept {z1.fill(0);z2.fill(0);}
 double sample(const Bell& b,double x) noexcept {for(int i=0;i<b.order;i++){const auto& s=b.sections[i];const double y=s.b0*x+z1[i];z1[i]=s.b1*x-s.a1*y+z2[i];z2[i]=s.b2*x-s.a2*y;x=y;}return x;}
};
// Identical response used by the graph and audio filters.
inline Complex transfer(const Bell& b,Complex z) noexcept {
 const Complex z2=z*z;Complex h=1.;
 for(int i=0;i<b.order;i++){const auto& s=b.sections[i];h*=(s.b0+s.b1*z+s.b2*z2)/(1.+s.a1*z+s.a2*z2);}return h;
}
// Profile changes crossfade two independently initialized filter states.
// Same-profile coefficient updates follow the native smoothed controls.
class LiveBell {
 Bell current_{},old_{};BellState state_,oldState_;
 int remaining_=0,total_=1;bool ready_=false;
 double sr_=0,hz_=0,q_=0,db_=0;int profile_=-1;
 public:
 void reset() noexcept {state_.reset();oldState_.reset();remaining_=0;ready_=false;profile_=-1;}
 bool configure(double sr,double hz,double q,double db,int profile) noexcept {
  if(ready_&&sr==sr_&&hz==hz_&&q==q_&&db==db_&&profile==profile_)return true;
  if(remaining_>0&&profile!=profile_)return true;
  Bell next;if(!designBell(sr,hz,q,db,Shape(profile),next))return false;
  if(!ready_){state_.reset();ready_=true;}
  else if(profile!=profile_){old_=current_;oldState_=state_;state_.reset();total_=remaining_=std::max(1,int(sr*.020));}
  current_=next;sr_=sr;hz_=hz;q_=q;db_=db;profile_=profile;return true;
 }
 double sample(double x) noexcept {
  const double y=state_.sample(current_,x);if(remaining_<=0)return y;
  const double old=oldState_.sample(old_,x),t=double(total_-remaining_+1)/total_;--remaining_;
  return std::lerp(old,y,t*t*(3.-2.*t));
 }
};
} // namespace excalibur::precision
