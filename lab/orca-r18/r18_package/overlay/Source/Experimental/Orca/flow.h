#pragma once
#include "kernels.h"
namespace orca {
struct Pitch {double hz=0, harmonic=0; bool valid=false;};
// Independent, pitch-only observation. No correction authority.
struct Flow {
 static constexpr int W=576,H=48; // 240 ms, 20 ms hop
 std::array<double,W> ring{}; size_t n=0; Pitch pitch{}; std::array<Peak,170> spectrum{}; int peakCount=0; double previous=0; int confirmations=0;
 Pitch analyze(){std::array<C,N> a{}; double sum=0;
  for(int i=0;i<W;++i){double w=.5-.5*std::cos(2*pi*i/(W-1));a[i]=ring[(n-W+i)%W]*w;sum+=w;}
  for(int i=1,j=0;i<N;i++){int b=N>>1;for(;j&b;b>>=1)j^=b;j^=b;if(i<j)std::swap(a[i],a[j]);}
  for(int len=2;len<=N;len*=2){C w0=std::polar(1.,-2*pi/len);for(int i=0;i<N;i+=len){C w=1;for(int j=0;j<len/2;j++){auto u=a[i+j],v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=w0;}}}
  std::array<Peak,170> p{};int count=0;double strongest=0;for(int k=16;k<=145;k++)strongest=std::max(strongest,2*std::abs(a[k])/sum);
  peakCount=0; if(strongest<1e-6)return {};
  for(int k=16;k<=145;k++){double l=std::abs(a[k-1]),m=std::abs(a[k]),r=std::abs(a[k+1]);if(m<=l||m<r||2*m/sum<.08*strongest)continue;double L=std::log(l+1e-30),M=std::log(m+1e-30),R=std::log(r+1e-30),den=L-2*M+R;double off=den<0?std::clamp(.5*(L-R)/den,-.5,.5):0;p[count++]={(k+off)*rate/N,2*m/sum};}
  spectrum=p;peakCount=count; Pitch out{};double best=0,second=0;for(int i=0;i<count;i++){auto x=p[i];if(x.hz<19.5||x.hz>80.5)continue;for(int j=0;j<count;j++){auto y=p[j];if(std::abs(y.hz-2*x.hz)>2||y.amp<x.amp*.15)continue;double score=std::min(x.amp,y.amp);if(score>best){second=best;best=score;out={(x.hz+y.hz/2)/2,y.hz,true};}else second=std::max(second,score);}}
  if(best<=0||second>.4*best)return {};return out;
 }
 bool push(double x){ring[n%W]=x;++n;if(n<W||n%H)return false;auto p=analyze();if(!p.valid){pitch={};confirmations=0;previous=0;return true;}if(previous>0&&std::abs(p.hz-previous)<=1.5)++confirmations;else confirmations=1;previous=p.hz;pitch=confirmations>=3?p:Pitch{};return true;}
};

}
