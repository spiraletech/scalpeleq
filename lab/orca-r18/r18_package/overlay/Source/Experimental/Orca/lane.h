#pragma once
// R16.0 research adapter: audio producer/consumer and worker are separate.
#include "observer.h"
#include "planner.h"
#include <atomic>
#include <cstdint>
#include <type_traits>
namespace orca {
template<class T,size_t N> struct Queue {
 static_assert((N&(N-1))==0 && std::is_trivially_copyable_v<T> && std::atomic<uint64_t>::is_always_lock_free);
 std::array<T,N> q{}; alignas(64) std::atomic<uint64_t> w{0}; alignas(64) std::atomic<uint64_t> r{0};
 bool push(T v) noexcept {auto a=w.load(std::memory_order_relaxed);if(a-r.load(std::memory_order_acquire)>=N)return false;q[a&(N-1)]=v;w.store(a+1,std::memory_order_release);return true;}
 bool pop(T& v) noexcept {auto a=r.load(std::memory_order_relaxed);if(a==w.load(std::memory_order_acquire))return false;v=q[a&(N-1)];r.store(a+1,std::memory_order_release);return true;}
};
struct Config {double lo=60,hi=120,boundDb=0;int domain=0;bool armed=false,permission=false; bool operator==(const Config&)const=default;};
struct Sample {uint64_t epoch=0,index=0,sequence=0; double m=0,s=0; Config cfg{};};
struct Command {uint64_t epoch=0,index=0;double hz=0,q=0,cut=0;bool active=false;int mask=0;double root=0,observedCenter=0;bool evidence=false;};
struct Telemetry {uint64_t epoch=0,sample=0,sourceSample=0;double fundamental=0,center=0,nominalCutDb=0,request=0;bool fresh=false;};
struct Delta {double m=0,s=0,soloM=0,soloS=0;};
// Worker-only spatial power isolation: 8th order Butterworth LP at 165 Hz.
// The audio path and original observer samples are unchanged.
struct SpatialFocus {
 struct Section { double b0=0,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
  double step(double x) noexcept {double y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}
 };
 std::array<Section,4> sections{};
 SpatialFocus(){const double w=2*pi*165/rate,c=std::cos(w);for(int k=0;k<4;++k){double Q=1/(2*std::cos((2*k+1)*pi/16)),a=std::sin(w)/(2*Q),d=1+a;sections[k]={(1-c)/(2*d),(1-c)/d,(1-c)/(2*d),-2*c/d,(1-a)/d};}}
 void reset() noexcept {for(auto& b:sections)b.z1=b.z2=0;}
 double step(double x) noexcept {for(auto& b:sections)x=b.step(x);return x;}
};
class Lane {
 const double sr,alpha; double phase=0; std::array<std::array<double,4>,2> lp{};
 Queue<Sample,2048> input; Queue<Command,64> output; Queue<Telemetry,64> visual;
 uint64_t epoch=1,index=0,sequence=0; Config cfg{}; bool dropping=false;
 Command target{}; std::array<reflex_kernel::Filter,4> filters{};double hz=0,q=0,cut=0,wet=0;int warm=0,installedDomain=0,installedMask=0;
 // Only worker touches following state. Construct observers off audio thread.
 Observer mid,side; uint64_t workerEpoch=0,workerSeq=0; int plannedM=-1,plannedS=-1; double plannedHz=0;planning::Candidate candidate{};
 SpatialFocus focusM,focusS;
 int plannedMask=0,presence=0,presenceFrames=0,powerCount=0; double powerM=0,powerS=0;
 void invalidate() noexcept {++epoch;target={};phase=0;lp={};}
 void resetWorker(const Sample& p){mid.reset(p.cfg.lo,p.cfg.hi);side.reset(p.cfg.lo,p.cfg.hi);workerEpoch=p.epoch;plannedM=plannedS=-1;candidate={};plannedHz=0;plannedMask=presence=presenceFrames=powerCount=0;powerM=powerS=0;focusM.reset();focusS.reset();}
 void install(Command c) noexcept {hz=c.hz;q=c.q;cut=c.cut;installedDomain=cfg.domain;installedMask=c.mask;for(auto& f:filters)f.init(sr,hz,q,cut);warm=int(.06*sr);}
public:
 uint64_t drops=0; double lastWet()const noexcept{return wet;} uint64_t generation()const noexcept{return epoch;}
 explicit Lane(double s):sr(s),alpha(1-std::exp(-2*pi*500/s)),mid(s,true),side(s,true){}
 void configure(Config c) noexcept {if(!std::isfinite(c.lo)||!std::isfinite(c.hi)||!std::isfinite(c.boundDb)||c.lo<20||c.hi>20000||c.lo>=c.hi||c.domain<0||c.domain>2){c=Config{};}if(!(c==cfg)){cfg=c;invalidate();}}
 void discontinuity() noexcept {invalidate();}
 // Owner transitions occur with audio-side authority; worker remains isolated.
 void suspendAudio() noexcept {cfg.armed=false;invalidate();wet=0;hz=q=cut=0;warm=0;filters={};dropping=false;}
 bool needsProcessing() const noexcept {return cfg.armed||wet>0;}

 void poll() noexcept {Command c;for(int k=0;k<64&&output.pop(c);++k)if(c.epoch==epoch&&c.index<=index&&c.index>=target.index)target=c;}
 Telemetry snapshot() const noexcept {bool f=cfg.armed&&fresh();return {epoch,index,f?target.index:0,f?target.root:0,wet>0?hz:(f?target.observedCenter:0),20*std::log10(1-wet*(1-std::pow(10.,-cut/20))),f&&target.evidence?1.:0.,f};}
 void publish() noexcept {visual.push(snapshot());}
 bool readTelemetry(Telemetry& t) noexcept {return visual.pop(t);}
 uint64_t fftCallsWorkerOnly()const noexcept{return mid.fftCalls+side.fftCalls;}
 bool fresh()const noexcept{return target.epoch==epoch&&target.index<=index&&index-target.index<=uint64_t(.09*sr);}
 Delta process(double m,double s,double sm,double ss) noexcept {
  ++index; if(!needsProcessing())return {}; if(cfg.armed){double v[2]{m,s};for(int j=0;j<2;++j)for(double& z:lp[j]){z+=alpha*(v[j]-z);v[j]=z;}phase+=rate;if(phase>=sr){phase-=sr;++sequence;if(!input.push({epoch,index,sequence,v[0],v[1],cfg})){++drops;if(!dropping){invalidate();dropping=true;}}else dropping=false;}}
  bool valid=cfg.armed&&cfg.permission&&fresh()&&target.cut>0&&target.hz>cfg.lo+5&&target.hz<cfg.hi-5;
  bool same=valid&&hz==target.hz&&q==target.q&&cut==target.cut&&installedDomain==cfg.domain&&installedMask==target.mask;
  if(valid&&!same&&wet==0){install(target);same=true;}
  // On a domain change hard-stop rather than leak a stale delta to the protected domain.
  if(installedDomain!=cfg.domain)wet=0;
  double d[4]{};if(hz>0){double v[4]{m,s,sm,ss};for(int j=0;j<4;++j)d[j]=filters[j].delta(v[j]);if(warm>0)--warm;}
  double aim=same&&target.active&&warm==0?1:0;double step=1/(sr*(aim>wet?.035:.005));wet+=std::clamp(aim-wet,-step,step);if(wet<1e-12)wet=0;
  return {(cfg.domain!=2&&(installedMask&1))?wet*d[0]:0.,(cfg.domain!=1&&(installedMask&2))?wet*d[1]:0.,(cfg.domain!=2&&(installedMask&1))?wet*d[2]:0.,(cfg.domain!=1&&(installedMask&2))?wet*d[3]:0.};
 }
 size_t service(size_t budget=256){Sample p;size_t n=0;while(n<budget&&input.pop(p)){++n;if(p.epoch!=workerEpoch||(workerSeq&&p.sequence!=workerSeq+1))resetWorker(p);workerSeq=p.sequence;
  double t=p.index/sr;if(p.cfg.domain!=2)mid.observeSample(p.m,t);if(p.cfg.domain!=1)side.observeSample(p.s,t);
  // Classify spatial presence from a 40 ms low-pass power observation.
  // An absent component is not a disagreement. Require two consistent
  // frames before granting new authority; invalidate immediately on change.
  const double focusedM=focusM.step(p.m),focusedS=focusS.step(p.s);
  powerM+=focusedM*focusedM;powerS+=focusedS*focusedS;
  if(++powerCount==96){
   const double peak=std::max(powerM,powerS);int next=0;
   if(peak>96*1e-16){if(powerM>=peak*1e-6)next|=1;if(powerS>=peak*1e-6)next|=2;}
   if(next!=presence){presence=next;presenceFrames=1;}else presenceFrames=std::min(2,presenceFrames+1);
   powerM=powerS=0;powerCount=0;
  }
  const int mask=p.cfg.domain==1?1:p.cfg.domain==2?2:(presenceFrames>=2?presence:0);
  auto& o=mask==2?side:mid;
  const bool agree=mask!=3||(mid.identity.stable&&side.identity.stable&&std::abs(mid.identity.f0-side.identity.f0)<.8&&std::abs(mid.identity.other-side.identity.other)<1.2);
  const bool ready=mask!=0&&o.identity.stable&&agree;
  if(ready&&p.cfg.permission&&(plannedMask!=mask||plannedM!=mid.acquisitions||plannedS!=side.acquisitions)){
   const int planDomain=mask==3?0:mask==1?1:2;
   candidate=planning::plan(sr,planDomain,{o.identity.f0,o.identity.other,p.cfg.lo,p.cfg.hi},p.cfg.boundDb);
   plannedHz=o.identity.other;plannedM=mid.acquisitions;plannedS=side.acquisitions;plannedMask=mask;
  }
  if(p.sequence%24==0){bool valid=ready&&plannedMask==mask&&candidate.depth>0&&std::abs(plannedHz-o.identity.other)<1.2;
   output.push({p.epoch,p.index,valid?plannedHz:0,valid?candidate.q:0,valid?candidate.depth:0,valid&&o.active&&(mask!=3||side.active),valid?mask:0,ready?o.identity.f0:0,ready?o.identity.other:0,ready&&o.active&&(mask!=3||side.active)});}

 }return n;}
};
}
