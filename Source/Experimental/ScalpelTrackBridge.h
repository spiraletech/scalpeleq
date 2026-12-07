#pragma once
#include "ScalpelTrackDetector.h"
#include <atomic>
#include <cstdint>
#include <type_traits>
namespace implant {
template<class T,size_t Capacity> class Queue {
 static_assert((Capacity&(Capacity-1))==0 && std::is_trivially_copyable_v<T>);
 static_assert(std::atomic<uint64_t>::is_always_lock_free);
 std::array<T,Capacity> slots{};
 alignas(64) std::atomic<uint64_t> write{0};
 alignas(64) std::atomic<uint64_t> read{0};
public:
 bool push(const T& v) noexcept {auto w=write.load(std::memory_order_relaxed);if(w-read.load(std::memory_order_acquire)>=Capacity)return false;slots[w&(Capacity-1)]=v;write.store(w+1,std::memory_order_release);return true;}
 bool pop(T& v) noexcept {auto r=read.load(std::memory_order_relaxed);if(r==write.load(std::memory_order_acquire))return false;v=slots[r&(Capacity-1)];read.store(r+1,std::memory_order_release);return true;}
};
struct Input {uint64_t epoch=0,sample=0;double m=0,s=0,lo=40,hi=160;};
struct Control {uint64_t epoch=0,sample=0;Frame frame{};};
struct Telemetry {uint64_t epoch=0,sample=0,sourceSample=0;double fundamental=0,center=0,nominalCutDb=0,request=0;bool fresh=false;};
class Bridge {
 Queue<Input,1024> inputs;
 Queue<Control,64> outputs;
 Queue<Telemetry,64> visual;
 Detector worker;
 uint64_t workerEpoch=0,workerSample=0;
 void resetWorker(const Input& p){worker.bounds(p.lo,p.hi);worker.pos=worker.filled=worker.count=0;worker.frame=Frame{};workerEpoch=p.epoch;workerSample=0;}
 const double alpha;const int dec;
 std::array<std::array<double,4>,2> lp{};
 int sub=0;bool dropping=false;
 uint64_t epoch=1;
 Control target{};
 SVF mf,sf,soloMf,soloSf;
 double slow=0,g=0;int hold=0,update=0;
 const double sm,fs,envAlpha,fastRelease;
 const bool transientGate;
public:
 const double sr;int domain;bool on;
 double center=110,mix=0,lo=40,hi=160;
 uint64_t sampleIndex=0,dropped=0;
 Frame frame{};
 Bridge(double rate,int dom,bool enabled,bool gate=true):worker(rate),alpha(1-std::exp(-2*pi*500/rate)),dec(std::max(1,int(std::round(rate/2400)))),sm(1-std::exp(-1/(.035*rate))),fs(1-std::exp(-1/(.020*rate))),envAlpha(1-std::exp(-1/(.05*rate))),fastRelease(1-std::exp(-1/(.001*rate))),transientGate(gate),sr(rate),domain(dom),on(enabled){worker.prepare();g=std::tan(pi*center/sr);}
 void suspendAudio() noexcept {on=false;++epoch;target={};frame={};lp={};sub=0;hold=0;slow=0;mix=0;mf={};sf={};soloMf={};soloSf={};dropping=false;}
 void route(int d) noexcept {if(d<0||d>2||d==domain)return;domain=d;++epoch;target={};frame={};lp={};sub=0;hold=0;slow=0;mix=0;mf={};sf={};soloMf={};soloSf={};}
 void bounds(double l,double h) noexcept {if(!std::isfinite(l)||!std::isfinite(h)||l<20||h>20000||l>=h||(l==lo&&h==hi))return;lo=l;hi=h;++epoch;target={};frame={};}
 void setEnabled(bool enabled) noexcept {if(enabled==on)return;on=enabled;++epoch;target={};frame={};lp={};sub=0;hold=0;slow=0;}
 size_t service(size_t budget=128) noexcept {Input p;size_t n=0;while(n<budget&&inputs.pop(p)){++n;if(p.epoch!=workerEpoch||(workerSample&&p.sample!=workerSample+uint64_t(dec)))resetWorker(p);workerSample=p.sample;
   worker.ring[0][worker.pos]=p.m;worker.ring[1][worker.pos]=p.s;worker.pos=(worker.pos+1)%worker.win;worker.filled=std::min(worker.win,worker.filled+1);
   if(++worker.count>=worker.hop){worker.count=0;if(worker.filled==worker.win){worker.analyze();outputs.push({p.epoch,p.sample,worker.frame});}}
 }return n;}
 void poll() noexcept {Control q;for(int i=0;i<64&&outputs.pop(q);++i){if(q.epoch==epoch&&q.sample<=sampleIndex&&q.sample>=target.sample)target=q;}}
 bool fresh() const noexcept {return on&&target.epoch==epoch&&target.sample<=sampleIndex&&sampleIndex-target.sample<=uint64_t(.05*sr);}
 Telemetry snapshot() const noexcept {return {epoch,sampleIndex,target.sample,frame.fundamental,center,20*std::log10(1-.2920542156158621*mix),frame.request,fresh()};}
 void publish() noexcept {visual.push(snapshot());}
 bool readTelemetry(Telemetry& t) noexcept {return visual.pop(t);}
 void process(double &m,double &s,double observeM,double observeS,double* soloM=nullptr,double* soloS=nullptr) noexcept {
  ++sampleIndex;
  if(!on&&mix==0){mf={};sf={};soloMf={};soloSf={};return;}
  const double dm=domain==2?0:observeM,ds=domain==1?0:observeS,p=dm*dm+ds*ds;
  if(on){if(transientGate&&sampleIndex>sr*.1&&p>12*std::max(slow,1.e-8)&&p>1.e-4)hold=int(.04*sr);slow+=envAlpha*(p-slow);
   for(int ch=0;ch<2;ch++){double x=ch?ds:dm;for(double& z:lp[ch]){z+=alpha*(x-z);x=z;}}
   if(++sub>=dec){sub=0;if(inputs.push({epoch,sampleIndex,lp[0][3],lp[1][3],lo,hi}))dropping=false;else{++dropped;if(!dropping){++epoch;target={};frame={};dropping=true;}}}
  }
  frame=fresh()?target.frame:Frame{};
  const bool valid=fresh()&&frame.center>lo+5&&frame.center<hi-5&&frame.fundamental>=fMin&&frame.fundamental<=fMax;
  center+=fs*((valid?frame.center:center)-center);
  const bool blocked=hold>0||!valid;
  if(hold>0)--hold;
  mix+=(blocked?fastRelease:sm)*((blocked?0:frame.request)-mix);if(mix<1.e-12)mix=0;
  if(--update<=0){g=std::tan(pi*center/sr);update=16;}
  const double cut=.2920542156158621*mix;
  if(domain!=2)m-=cut*mf.band(m,g);
  if(domain!=1)s-=cut*sf.band(s,g);
  if(soloM&&domain!=2)*soloM-=cut*soloMf.band(*soloM,g);
  if(soloS&&domain!=1)*soloS-=cut*soloSf.band(*soloS,g);
 }
};
}
