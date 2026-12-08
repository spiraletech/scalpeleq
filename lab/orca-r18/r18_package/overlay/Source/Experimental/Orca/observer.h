#pragma once
#include "kernels.h"
#include "flow.h"
#include <cstdint>
namespace orca {
struct Observer {
 // TEMPO: bound the lifetime of short-path correction independently of deep evidence.
#ifndef ORCA_SHORT_LEASE_MS
#define ORCA_SHORT_LEASE_MS 80
#endif
#ifndef ORCA_LEASE_AGE_MS
#define ORCA_LEASE_AGE_MS 1250
#endif
#ifndef ORCA_MEDIUM_LEASE_MS
#define ORCA_MEDIUM_LEASE_MS 280
#endif
 bool shortIdentity=false;
 Flow flow{}; Observation shortPrevious{}; int shortConfirm=0;
 static constexpr int hop=96, stride=192, historySize=2*window, evidenceCount=4;
 double sr,phase=0,alpha; double territoryLo=60,territoryHi=120; std::array<double,4> lp{}; std::array<double,historySize> history{}; size_t n=0, freshStart=0;
 std::vector<double> a,b,frame,guardFrame,ownershipFrame; int guardBad=0,ownershipBad=0; Observation identity{}; Envelope pre{},last{};
 bool havePre=false,collecting=false,active=false,permit; std::array<Envelope,evidenceCount> ev{}; std::array<double,evidenceCount> evTime{}; int count=0,acquisitions=0,decisions=0,starts=0,releases=0; double tau=0,activeTime=0, firstIdentity=-1,lastIdentity=-1; std::vector<double> times, roots, targets; bool prepared=false;
 size_t cachedStart=0; bool cached=false; Observation cachedObs{}; uint64_t fftCalls=0;
 void reset(double lo,double hi){territoryLo=lo;territoryHi=hi;n=freshStart=0;identity={};pre=last={};havePre=collecting=active=false;count=acquisitions=decisions=starts=releases=0;tau=activeTime=0;firstIdentity=lastIdentity=-1;cached=false;guardBad=ownershipBad=0;flow={};shortPrevious={};shortConfirm=0;shortIdentity=false;}
 Observation evaluate(std::vector<double>& v,size_t start){read(v,start);++fftCalls;return observe(v,territoryLo,territoryHi);}
 explicit Observer(double s,bool p):sr(s),alpha(1-std::exp(-2*pi*500/s)),a(window),b(window),frame(hop),guardFrame(hop),ownershipFrame(192),permit(p){}
 static double family(Envelope e){return std::hypot(e.root,e.harmonic);}
 void read(std::vector<double>& v,size_t start){for(size_t i=0;i<v.size();++i)v[i]=history[(start+i)%historySize];}
 void recover(){guardBad=ownershipBad=0;active=false;collecting=false;havePre=false;identity={};count=0;freshStart=n;flow={};shortPrevious={};shortConfirm=0;shortIdentity=false;}
 void observeSample(double x,double t){history[n%historySize]=x;++n;
  // Pitch estimation is independent of the presence of a competing tone.
  // A stable short candidate can seed the existing four-frame decay decision.
  if(!active&&!collecting&&flow.push(x)){
   Observation candidate{};
   if(flow.pitch.valid){candidate.f0=flow.pitch.hz;candidate.harmonic=flow.pitch.harmonic;
    double rootAmp=0,otherAmp=0;for(int i=0;i<flow.peakCount;++i){auto p=flow.spectrum[i];if(std::abs(p.hz-candidate.f0)<2)rootAmp=std::max(rootAmp,p.amp);}
    for(int i=0;i<flow.peakCount;++i){auto p=flow.spectrum[i];bool harmonic=false;for(int h=1;h<=8;++h)harmonic|=std::abs(p.hz-h*candidate.f0)<3.;if(!harmonic&&p.hz>territoryLo+5&&p.hz<territoryHi-5&&p.hz>=40&&p.hz<=160&&std::abs(p.hz-candidate.harmonic)>10&&p.amp>.2*rootAmp&&p.amp>otherAmp){candidate.other=p.hz;otherAmp=p.amp;}}
   }
   if(candidate.other>0&&shortPrevious.other>0&&std::abs(candidate.f0-shortPrevious.f0)<.8&&std::abs(candidate.other-shortPrevious.other)<1.2)++shortConfirm;else shortConfirm=1;
   shortPrevious=candidate;
   if(candidate.other>0&&shortConfirm>=2&&(!identity.stable||std::abs(candidate.f0-identity.f0)>1.5||std::abs(candidate.other-identity.other)>1.5)){
    candidate.stable=true;identity=candidate;shortIdentity=true;havePre=false;++acquisitions;if(firstIdentity<0)firstIdentity=t;lastIdentity=t;
   }
  }

  // A veto only. An active correction must still match its established
  // harmonic model on a 40 ms window examined every 10 ms.
  if(active && shortIdentity && activeTime-lastIdentity<=ORCA_LEASE_AGE_MS*.001 && t-activeTime>=(activeTime-lastIdentity<=.65?ORCA_SHORT_LEASE_MS:ORCA_MEDIUM_LEASE_MS)*.001){++releases;recover();return;}
  if(active && n%24==0 && n>=hop){
   read(guardFrame,n-hop);auto g=fit(guardFrame,rate,identity);
   const bool mismatch=g.residual>.12 || family(g)>1.25*family(ev[0]);
   guardBad=mismatch?guardBad+1:0;
   // GLIDE-inspired independent alternative harmonic hypothesis, restricted to
   // roots whose second harmonic overlaps the active correction target.
   // Only a veto; never grants correction authority.
   bool ownership=false;
   if(n>=ownershipFrame.size()){
    read(ownershipFrame,n-ownershipFrame.size());
    auto old=fit(ownershipFrame,rate,identity);
    double root=identity.other*.5;
    if(root>=20&&root<=80&&std::abs(root-identity.f0)>2){
     Observation alt{root,identity.other,identity.f0};
     auto a=fit(ownershipFrame,rate,alt);
     ownership=a.residual<.12&&a.residual<.5*old.residual&&a.root>.25*family(old)&&a.root>.15*a.harmonic;
    }
   }
   ownershipBad=ownership?ownershipBad+1:0;
   if(ownershipBad>=2){++releases;recover();return;}

   if(guardBad>=2){++releases;recover();return;}
  }
  if(n%hop)return;
  if(!collecting&&!active&&n%stride==0 && n-freshStart>=size_t(acquisitions?window+stride:historySize) ){
   size_t startA=n-(acquisitions?window+stride:historySize),startB=n-window;
   auto oa=cached&&cachedStart==startA?cachedObs:evaluate(a,startA);
   auto ob=evaluate(b,startB);cached=true;cachedStart=startB;cachedObs=ob;auto o=combine(oa,ob);
   if(o.stable&&o.other>territoryLo+5&&o.other<territoryHi-5&&std::abs(o.other-o.harmonic)>10){
    if(!havePre||std::abs(identity.other-o.other)>1||std::abs(identity.f0-o.f0)>1){identity=o;shortIdentity=false;havePre=false;++acquisitions;if(firstIdentity<0)firstIdentity=t;lastIdentity=t;}
   }else if(!flow.pitch.valid||std::abs(flow.pitch.hz-identity.f0)>1.5){identity={};havePre=false;}
  }
  if(identity.f0<=0)return;read(frame,n-hop);auto e=fit(frame,rate,identity);
  if(active){if(e.residual>.12||family(e)>1.25*family(ev[0])||e.other>1.05*last.other||e.other<.1*ev[0].other||t-activeTime>.65){++releases;recover();}else last=e;return;}
  if(!havePre){pre=e;havePre=true;return;}
  if(!collecting){double f=family(e)/std::max(family(pre),1e-15),o=e.other/std::max(pre.other,1e-15);if(f<.3982&&o/f>1.995&&e.residual<=.12){collecting=true;ev[0]=e;evTime[0]=t;count=1;}else pre=e;return;}
  // First evaluate the original four-frame decision. A bounded quarantine
  // is a fallback only, never a veto on a previously valid decision.
  if(count==3 && t-evTime[2]>.160001){recover();return;}
  evTime[count]=t;ev[count++]=e;if(count<evidenceCount)return;
  bool ok=true;double sx=0,sy=0,sxx=0,sxy=0;for(int i=0;i<count;++i){auto z=ev[i];double tt=evTime[i]-evTime[0],y=std::log(std::max(z.other,1e-15));sx+=tt;sy+=y;sxx+=tt*tt;sxy+=tt*y;ok &= z.residual<=.12&&family(z)<=1.25*family(ev[0]);if(i)ok &= z.other<=1.05*ev[i-1].other;}
  double slope=(count*sxy-sx*sy)/(count*sxx-sx*sx);tau=slope<0?-1/slope:1e9;ok &= tau>=.1&&tau<=.65;double intercept=(sy-slope*sx)/count;for(int i=0;i<count;++i)ok &= std::abs(std::log(std::max(ev[i].other,1e-15))-(intercept+slope*(evTime[i]-evTime[0])))<=.2;
  const double dt=t-evTime[2];
  const double slope0=std::log(std::max(ev[2].other,1e-15)/std::max(ev[0].other,1e-15))/(evTime[2]-evTime[0]);
  const double predicted=ev[2].other*std::exp(slope0*dt);
  const bool validEarly=ev[0].residual<=.12&&ev[1].residual<=.12&&ev[2].residual<=.12&&family(ev[1])<=1.25*family(ev[0])&&family(ev[2])<=1.25*family(ev[0])&&ev[1].other<=1.05*ev[0].other&&ev[2].other<=1.05*ev[1].other&&slope0<=-1/.65&&slope0>=-1/.1&&std::abs(std::log(std::max(ev[1].other,1e-15)/std::max(ev[0].other,1e-15))-slope0*(evTime[1]-evTime[0]))<=.2;
  if(dt>.040001)ok &= validEarly&&std::abs(std::log(std::max(e.other,1e-15)/std::max(predicted,1e-15)))<=.2;
  if(!ok&&validEarly&&dt<.159999){count=3;return;}
  collecting=false;
  if(ok){++decisions;if(permit){active=true;activeTime=t;last=e;return;}}
  recover();
 }
 void process(double x,double t){double y=x;for(double& z:lp){z+=alpha*(y-z);y=z;}phase+=rate;if(phase>=sr){phase-=sr;observeSample(y,t);}}
};
}
