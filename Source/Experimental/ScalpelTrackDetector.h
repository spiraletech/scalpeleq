#pragma once
// TRACK R14: sub/bass observation; actual harmonic correction remains territory-gated.
#include <array>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
namespace implant {
using C=std::complex<double>; constexpr double pi=std::numbers::pi;
constexpr int N=2048, WMAX=600;
constexpr double fMin=20,fMax=80;
struct Frame{double fundamental=0,center=110,mix=0,ratio=0,request=0;};
struct Detector {
 double sr,ds,alpha; int dec,win,hop,pos=0,filled=0,count=0,sub=0,streak=0; double prev=0; double lo=40,hi=160;
 std::array<std::array<double,4>,2> lp{}; std::array<std::array<double,WMAX>,2> ring{}; std::array<double,WMAX> window{}; std::array<C,N> fft{},tw{}; std::array<double,N/2> power{}; std::array<int,N> rev{}; double ws=0; Frame frame{};
 Detector(double s):sr(s),ds(0),alpha(0),dec(1) {}
 void prepare(){dec=std::max(1,int(std::round(sr/2400)));ds=sr/dec;alpha=1-std::exp(-2*pi*500/sr);win=int(std::round(ds*.2));hop=int(std::round(ds*.01));for(int i=0;i<win;i++){window[i]=.5-.5*std::cos(2*pi*i/(win-1));ws+=window[i];}for(int i=0;i<N;i++){int k=i,r=0;for(int j=0;j<11;j++){r=(r<<1)|(k&1);k>>=1;}rev[i]=r;tw[i]=std::polar(1.,-2*pi*i/N);}}
 double response(double f)const{double v=1-alpha;return std::pow(alpha/std::sqrt(1+v*v-2*v*std::cos(2*pi*f/sr)),4);}
 void bounds(double l,double h){lo=l;hi=h;streak=0;prev=0;frame.request=0;frame.fundamental=0;frame.ratio=0;}
 void analyze(){power.fill(0);for(int ch=0;ch<2;ch++){fft.fill({});for(int j=0;j<win;j++)fft[rev[j]]=ring[ch][(pos+j)%win]*window[j];for(int len=2;len<=N;len*=2)for(int i=0;i<N;i+=len)for(int j=0;j<len/2;j++){auto a=fft[i+j],b=fft[i+j+len/2]*tw[j*N/len];fft[i+j]=a+b;fft[i+j+len/2]=a-b;}for(int k=1;k<N/2;k++)power[k]+=std::norm(fft[k]);}
  double df=ds/N;auto amp=[&](int k){return 2*std::sqrt(power[k])/ws/std::max(.1,response(k*df));}; auto peak=[&](int k){return power[k]>power[k-1]&&power[k]>=power[k+1];};int best=0;double A=0;
  // First measure the strongest peak, then prefer a credible lower
  // fundamental when its second harmonic would otherwise win the search.
  const int first=std::max(1,int(std::floor(fMin/df))),last=int(std::ceil(fMax/df));
  for(int k=first;k<=last;k++){if(peak(k)&&amp(k)>A){best=k;A=amp(k);}}
  const double strongest=A;
  for(int k=first;k<best;k++){
      if(!peak(k))continue;
      const double a=amp(k);
      if(a>=.012&&a>=.42*strongest&&amp(2*k)>=.65*a){best=k;A=a;break;}
  }
  frame.request=0;frame.fundamental=0;frame.ratio=0;
  if(best==0||A<.012){streak=0;prev=0;return;}
  double l=std::log(std::max(1e-20,power[best-1])),m=std::log(std::max(1e-20,power[best])),r=std::log(std::max(1e-20,power[best+1]));double den=l-2*m+r;double f=(best+(den<0?std::clamp(.5*(l-r)/den,-.5,.5):0))*df;double h=2*f;frame.fundamental=f;
  double speed=prev>0?std::clamp((f-prev)*ds/hop,-60.,60.):0.;prev=f;double target=2*(f+speed*.05);if(f<fMin||f>fMax||h<=lo+5||h>=hi-5||target>=hi-5||target<=lo+5){streak=0;return;} frame.center=target;
  double ratio=amp(int(std::round(h/df)))/A;frame.ratio=ratio;double sq=0;int nb=0;bool ambiguous=false;
  for(int k=std::max(1,int(std::ceil(fMin/df)));k<=std::min(N/2-2,int(240/df));k++){double a=amp(k),hz=k*df;sq+=a*a;nb++;if(peak(k)&&std::min({std::abs(hz-f),std::abs(hz-2*f),std::abs(hz-3*f)})>15&&a>A*.42)ambiguous=true;}
  double want=ambiguous||A<1.5*std::sqrt(sq/nb)?0:std::clamp((ratio-.65)/.55,0.,1.);streak=want>.01?std::min(3,streak+1):0;frame.request=streak>=3?want:0;
 }
};
struct SVF{double ic1=0,ic2=0;double band(double x,double g) noexcept{constexpr double k=.2;double a1=1/(1+g*(g+k)),v3=x-ic2,v1=a1*(ic1+g*v3),v2=ic2+g*v1;ic1=2*v1-ic1;ic2=2*v2-ic2;return k*v1;}};
}
