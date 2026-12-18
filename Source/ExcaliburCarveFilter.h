#pragma once
#include <array>
#include <bit>
#include <cstdint>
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
// Stable append-only choice indices. Bell retains the approved R03 design.
enum class Type:int {bell,lowShelf,lowCut,highShelf,highCut,notch,bandPass,tiltShelf,flatTilt,allPass};
inline constexpr std::array<const char*,10> typeNames{
 "Bell","Low Shelf","Low Cut","High Shelf","High Cut","Notch","Band Pass","Tilt Shelf","Flat Tilt","All Pass"};
inline bool usesGain(int type) noexcept {return type==0||type==1||type==3||type==7||type==8;}
// Shape-only filters retain their original 0 dB response; their signed gain trims the filter branch.
inline bool supportsGain(int type) noexcept {return type>=0&&type<=9;}
inline double markerDb(int type,double gain) noexcept {
 switch(type){case 1:case 3:return gain*.5;case 2:case 4:return -3.;case 5:return -36.;
 case 6:case 7:case 8:case 9:return 0.;default:return gain;}
}
inline bool designType(double sr,double hz,double q,double db,int profile,int type,Bell& out) noexcept {
 if(type==0)return designBell(sr,hz,q,db,Shape(profile),out);
 if(type<1||type>9||profile<0||profile>3||!std::isfinite(sr)||sr<8000||
    !std::isfinite(hz)||hz<20||hz>20000||hz>sr*.45||!std::isfinite(q)||q<.3||q>96||
    !std::isfinite(db)||std::abs(db)>40)return false;
 Bell next;
 const int n=profile+1;
 const double w=2.*std::numbers::pi*hz/sr,c=std::cos(w),s=std::sin(w);
 const auto normalized=[](double b0,double b1,double b2,double a0,double a1,double a2){
    return Section{b0/a0,b1/a0,b2/a0,a1/a0,a2/a0};
 };
 const auto shelf=[&](double frequency,double gain,bool high){
    const double A=std::pow(10.,gain/40.),cw=std::cos(2.*std::numbers::pi*frequency/sr);
    const double sw=std::sin(2.*std::numbers::pi*frequency/sr);
    // S=1: monotonic RBJ shelf, no resonant overshoot.
    const double t=std::sqrt(2.*A)*sw;
    if(high)return normalized(A*((A+1)+(A-1)*cw+t),-2*A*((A-1)+(A+1)*cw),A*((A+1)+(A-1)*cw-t),
      (A+1)-(A-1)*cw+t,2*((A-1)-(A+1)*cw),(A+1)-(A-1)*cw-t);
    return normalized(A*((A+1)-(A-1)*cw+t),2*A*((A-1)-(A+1)*cw),A*((A+1)-(A-1)*cw-t),
      (A+1)+(A-1)*cw+t,-2*((A-1)+(A+1)*cw),(A+1)+(A-1)*cw-t);
 };
 if(usesGain(type)&&db==0.){out=next;return true;}
 if(type==1||type==3){
    next.order=n;for(int i=0;i<n;++i)next.sections[i]=shelf(hz,db/n,type==3);
 }else if(type==7){
    // Equal endpoints with profile-specific slope: n cascaded high
    // shelves plus a constant half-gain normalization.
    next.order=n;
    for(int i=0;i<n;++i)next.sections[i]=shelf(hz,db/n,true);
    const double scale=std::pow(10.,-db/40.);
    next.sections[0].b0*=scale;next.sections[0].b1*=scale;next.sections[0].b2*=scale;
 }else if(type==8){
    // Four distributed monotonic shelves approximate a smooth flat dB tilt
    // across the local frequency neighborhood. Not an exact power-law filter.
    next.order=4;
    const double spacing=1.0/(1.+.5*profile);
    for(int i=0;i<4;++i)next.sections[i]=shelf(std::clamp(hz*std::pow(2.,(i-1.5)*spacing),20.,std::min(20000.,sr*.45)),db*.25,true);
    const double scale=std::pow(10.,-db/40.);
    next.sections[0].b0*=scale;next.sections[0].b1*=scale;next.sections[0].b2*=scale;
 }else{
    next.order=n;
    for(int i=0;i<n;++i){
        const double butterQ=1./(2.*std::cos(std::numbers::pi*(2.*i+1)/(4.*n)));
        const double alpha=s/(2.*((type==2||type==4)?butterQ:q));
        const double a0=1.+alpha,a1=-2.*c,a2=1.-alpha;
        if(type==2)next.sections[i]=normalized((1+c)*.5,-(1+c),(1+c)*.5,a0,a1,a2);
        else if(type==4)next.sections[i]=normalized((1-c)*.5,1-c,(1-c)*.5,a0,a1,a2);
        else if(type==5)next.sections[i]=normalized(1.,-2.*c,1.,a0,a1,a2);
        else if(type==6)next.sections[i]=normalized(alpha,0.,-alpha,a0,a1,a2);
        else if(type==9)next.sections[i]=normalized(a2,a1,a0,a0,a1,a2);
        else return false;
    }
  if(db!=0.){
     const double scale=std::pow(10.,db/20.);
     next.sections[0].b0*=scale;next.sections[0].b1*=scale;next.sections[0].b2*=scale;
  }
 }
 for(int i=0;i<next.order;++i){
    const auto& v=next.sections[i];
    if(!std::isfinite(v.b0)||!std::isfinite(v.b1)||!std::isfinite(v.b2)||
       !std::isfinite(v.a1)||!std::isfinite(v.a2)||std::abs(v.a2)>=1.||
       1.+v.a1+v.a2<=0.||1.-v.a1+v.a2<=0.)return false;
 }
 out=next;return true;
}
// Exact, bounded, instance-local coefficient memoization. Each logical
// territory/slot gets its own cache line group; audio states are never shared.
class BellDesignCache {
 struct Entry {
    Bell value{};
    double sr=0.,hz=0.,q=0.,db=0.;
    int profile=-1,type=-1;
    bool valid=false;
 };
 std::array<std::array<Entry,16>,28> entries_{};
 static std::uint64_t hash(double x) noexcept {
    auto v=std::bit_cast<std::uint64_t>(x);
    v^=v>>33;v*=0xff51afd7ed558ccdULL;v^=v>>33;return v;
 }
public:
 void reset() noexcept {for(auto& group:entries_)for(auto& e:group)e.valid=false;}
 bool design(int slot,double sr,double hz,double q,double db,int profile,int type,Bell& out) noexcept {
    if(slot<0||slot>=28)return designType(sr,hz,q,db,profile,type,out);
    const auto h=hash(hz)^(hash(q)>>7)^(hash(db)>>13)^(hash(sr)>>19)^std::uint64_t(profile+4*type);
    auto& e=entries_[(size_t)slot][h&15u];
    if(!e.valid||e.sr!=sr||e.hz!=hz||e.q!=q||e.db!=db||e.profile!=profile||e.type!=type){
        Bell next;if(!designType(sr,hz,q,db,profile,type,next))return false;
        e.value=next;e.sr=sr;e.hz=hz;e.q=q;e.db=db;e.profile=profile;e.type=type;e.valid=true;
    }
    out=e.value;return true;
 }
};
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
inline Section territoryEdge(double sr,double frequency,bool highPass) noexcept {
 const double hz=std::clamp(frequency,20.,std::min(20000.,sr*.49));
 const double w=2.*std::numbers::pi*hz/sr,co=std::cos(w),alpha=std::sin(w)/(2.*.7071067811865476),norm=1./(1.+alpha);
 const double b0=(highPass?(1.+co):(1.-co))*.5*norm;
 return {b0,(highPass?-(1.+co):(1.-co))*norm,b0,-2.*co*norm,(1.-alpha)*norm};
}
inline Complex sectionTransfer(const Section& s,Complex z) noexcept {
 const Complex z2=z*z;return (s.b0+s.b1*z+s.b2*z2)/(1.+s.a1*z+s.a2*z2);
}
inline Complex territoryTransfer(double sr,double lo,double hi,Complex z) noexcept {
 return sectionTransfer(territoryEdge(sr,lo,true),z)*sectionTransfer(territoryEdge(sr,hi,false),z);
}
inline Complex localContribution(const Bell& b,double sr,double lo,double hi,double weight,Complex z) noexcept {
 return 1.+weight*territoryTransfer(sr,lo,hi,z)*(transfer(b,z)-1.);
}
// Profile changes crossfade two independently initialized filter states.
// Same-profile coefficient updates follow the native smoothed controls.
class LiveBell {
 Bell current_{},old_{};BellState state_,oldState_;
 int remaining_=0,total_=1;bool ready_=false;
 double sr_=0,hz_=0,q_=0,db_=0;int profile_=-1;
 public:
 void reset() noexcept {state_.reset();oldState_.reset();remaining_=0;ready_=false;profile_=-1;}
 bool configure(double sr,double hz,double q,double db,int profile,int type=0,
                BellDesignCache* cache=nullptr,int slot=-1) noexcept {
  const int key=profile+4*type;
  if(ready_&&sr==sr_&&hz==hz_&&q==q_&&db==db_&&key==profile_)return true;
  if(remaining_>0&&key!=profile_)return true;
  Bell next;
  if(!(cache?cache->design(slot,sr,hz,q,db,profile,type,next):designType(sr,hz,q,db,profile,type,next)))return false;
  if(!ready_){state_.reset();ready_=true;}
  else if(key!=profile_){old_=current_;oldState_=state_;state_.reset();total_=remaining_=std::max(1,int(sr*.020));}
  current_=next;sr_=sr;hz_=hz;q_=q;db_=db;profile_=key;return true;
 }
 double sample(double x) noexcept {
  const double y=state_.sample(current_,x);if(remaining_<=0)return y;
  const double old=oldState_.sample(old_,x),t=double(total_-remaining_+1)/total_;--remaining_;
  return std::lerp(old,y,t*t*(3.-2.*t));
 }
};
} // namespace excalibur::precision
