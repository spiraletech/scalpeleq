#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>
namespace orca {
inline constexpr double pi=std::numbers::pi;
inline constexpr int N=2048, rate=2400, window=1920; // 800 ms observation
using C=std::complex<double>;
struct Peak{double hz,amp;};
struct Observation{double f0=0,harmonic=0,other=0;bool ambiguous=false,stable=false;bool authorize=false;};
inline std::vector<Peak> peaks(const std::vector<double>& x){
 std::array<C,N> a{};double sum=0;
 for(int i=0;i<window;i++){double w=.5-.5*std::cos(2*pi*i/(window-1));a[i]=x[i]*w;sum+=w;}
 for(int i=1,j=0;i<N;i++){int b=N>>1;for(;j&b;b>>=1)j^=b;j^=b;if(i<j)std::swap(a[i],a[j]);}
 for(int len=2;len<=N;len*=2){C w0=std::polar(1.,-2*pi/len);for(int i=0;i<N;i+=len){C w=1;for(int j=0;j<len/2;j++){auto u=a[i+j],v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=w0;}}}
 std::vector<Peak> p;double strongest=0;for(int k=16;k<=170;k++)strongest=std::max(strongest,2*std::abs(a[k])/sum);
 for(int k=16;k<=170;k++){double l=std::abs(a[k-1]),m=std::abs(a[k]),r=std::abs(a[k+1]);if(m<=l||m<r||2*m/sum<std::max(1e-5,.08*strongest))continue;double L=std::log(l+1e-30),M=std::log(m+1e-30),R=std::log(r+1e-30),den=L-2*M+R;double off=den<0?std::clamp(.5*(L-R)/den,-.5,.5):0; p.push_back({(k+off)*rate/N,2*m/sum*std::exp(-.25*(L-R)*off)});}
 return p;
}
inline Observation observe(const std::vector<double>& x,double lo,double hi){auto p=peaks(x);Observation o;double best=0,second=0;for(auto a:p){if(a.hz<20-.25||a.hz>80+.25)continue;for(auto b:p){if(std::abs(b.hz-2*a.hz)>1.2||b.amp<a.amp*.2)continue;double score=std::min(a.amp,b.amp);if(score>best){second=best;best=score;o.f0=a.hz;o.harmonic=b.hz;}else second=std::max(second,score);}}if(best==0)return o;if(second>.4*best){o.ambiguous=true;return o;}double strongestOther=0;for(auto a:p){if(a.hz<=lo+5||a.hz>=hi-5||a.hz<40||a.hz>160)continue;bool harmonic=false;for(int n=1;n<=8;n++)if(std::abs(a.hz-n*o.f0)<2.)harmonic=true;if(!harmonic&&a.amp>.2*best&&a.amp>strongestOther){strongestOther=a.amp;o.other=a.hz;}}return o;}
inline Observation combine(Observation a,Observation b){a.stable=!a.ambiguous&&!b.ambiguous&&a.f0>0&&b.f0>0&&std::abs(a.f0-b.f0)<.8&&std::abs(a.harmonic-b.harmonic)<1.2&&((a.other==0&&b.other==0)||(a.other>0&&b.other>0&&std::abs(a.other-b.other)<1.2));a.authorize=false;return a;}
struct Envelope { double root=0,harmonic=0,other=0,residual=1; };
// Joint least-squares fit of three sine/cosine pairs. Avoids treating
// short-window leakage between nearby tones as independent energy.
inline Envelope fit(const std::vector<double>& x, double fs, const Observation& o) {
 double a[6][7]{}; double energy=0;
 for(size_t i=0;i<x.size();++i){double b[6];double t=i/fs;
  const double f[]{o.f0,o.harmonic,o.other};
  for(int j=0;j<3;++j){b[2*j]=std::sin(2*pi*f[j]*t);b[2*j+1]=std::cos(2*pi*f[j]*t);}
  energy+=x[i]*x[i];for(int j=0;j<6;++j){for(int k=0;k<6;++k)a[j][k]+=b[j]*b[k];a[j][6]+=b[j]*x[i];}}
 for(int j=0;j<6;++j){int pivot=j;for(int k=j+1;k<6;++k)if(std::abs(a[k][j])>std::abs(a[pivot][j]))pivot=k;
  if(std::abs(a[pivot][j])<1e-8)return {};for(int k=0;k<7;++k)std::swap(a[j][k],a[pivot][k]);
  double v=a[j][j];for(int k=j;k<7;++k)a[j][k]/=v;
  for(int k=0;k<6;++k)if(k!=j){double u=a[k][j];for(int m=j;m<7;++m)a[k][m]-=u*a[j][m];}}
 double err=0;for(size_t i=0;i<x.size();++i){double t=i/fs,p=0;const double f[]{o.f0,o.harmonic,o.other};for(int j=0;j<3;++j)p+=a[2*j][6]*std::sin(2*pi*f[j]*t)+a[2*j+1][6]*std::cos(2*pi*f[j]*t);err+=(x[i]-p)*(x[i]-p);}
 return {std::hypot(a[0][6],a[1][6]),std::hypot(a[2][6],a[3][6]),std::hypot(a[4][6],a[5][6]),err/std::max(energy,1e-30)};
}
namespace reflex_kernel {
inline constexpr double pi=std::numbers::pi;
struct Filter {double s1=0,s2=0,g=0,k=0,d=0;void init(double sr,double hz,double q,double cut){s1=s2=0;g=std::tan(pi*hz/sr);k=1/q;d=1-std::pow(10.,-cut/20.);}double delta(double x){double a=1/(1+g*(g+k)),v1=a*(s1+g*(x-s2)),v2=s2+g*v1;s1=2*v1-s1;s2=2*v2-s2;return -d*k*v1;}};
}
}
