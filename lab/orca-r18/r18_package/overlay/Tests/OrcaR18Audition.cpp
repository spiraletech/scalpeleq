#include "../Source/Experimental/ScalpelTrackWorkerOwner.h"
#include <iostream>
#include <fstream>
#include <iomanip>
extern bool other_tu();
int main(int argc,char** argv){
 std::ofstream audio;
 if(argc>1)audio.open(argv[1]);
 if(audio)audio<<"time,dryL,dryR,wetL,wetR\n"<<std::setprecision(12);
 int count=0,passed=0;
 std::cout<<"rate,domain,fixture,first_ms,peak_in,peak_out,delta_peak,protected_error,post_suspend_error,cut_db,pass\n"<<std::setprecision(10);
 for(double sr:{44100.,48000.,96000.,192000.})for(int domain=0;domain<3;++domain)for(int k=0;k<4;++k){
  implant::TrackWorkerOwner owner(sr,true);auto& b=owner.audioOnly();b.configure(2,60,120,domain,true,true,false,k!=1);prism::bands::v2::Config c{};
  double first=-1,pi=0,po=0,delta=0,prot=0,post=0,cut=0;bool finite=true;
  for(int i=0;i<int(2.85*sr);++i){double t=i/sr,u=t-2,r=.12,h=.15,o=.12;
   if(u>=0&&k!=2){r*=.2;h*=.2;o*=std::exp(-u/.22);}
   double m=r*sin(2*orca::pi*35*t)+h*sin(2*orca::pi*70*t+.5)+o*sin(2*orca::pi*86*t+.8),s=k==3?0:m*.5;
   if(i==int(2.65*sr))b.suspendAudio();
   b.beginSample();auto d=b.delta(2,c,m,s,m*.8,s*.8);double l=m+s,rr=m-s,wl=l+d.normalMid+d.normalSide,wr=rr+d.normalMid-d.normalSide;
   double e=std::max({std::abs(d.normalMid),std::abs(d.normalSide),std::abs(d.soloMid),std::abs(d.soloSide)});
   if(e>0&&first<0)first=u*1000;
   pi=std::max({pi,std::abs(l),std::abs(rr),std::abs(.8*l),std::abs(.8*rr)});po=std::max({po,std::abs(wl),std::abs(wr),std::abs(.8*l+d.soloMid+d.soloSide),std::abs(.8*rr+d.soloMid-d.soloSide)});delta=std::max(delta,e);
   if(domain==1||k==3)prot=std::max({prot,std::abs(d.normalSide),std::abs(d.soloSide)});if(domain==2)prot=std::max({prot,std::abs(d.normalMid),std::abs(d.soloMid)});
   if(t>=2.65)post=std::max(post,e);
   cut=std::min(cut,b.snapshotAudioOnly(2).nominalCutDb);finite &= std::isfinite(wl)&&std::isfinite(wr);
   if(audio&&sr==48000&&domain==0&&k==3)audio<<t<<','<<l<<','<<rr<<','<<wl<<','<<wr<<'\n';
  }
  bool active=implant::auditionEnabled&&(k==0||(k==3&&domain!=2));bool ok=finite&&pi<=std::pow(10.,-4./20)&&po<=std::pow(10.,-1./20)&&prot==0&&post==0&&other_tu()&&(active?(first>=0&&first<240&&cut<-.5&&delta>0):(first==-1&&cut==0&&delta==0));
  ++count;passed+=ok;std::cout<<sr<<','<<domain<<','<<k<<','<<first<<','<<pi<<','<<po<<','<<delta<<','<<prot<<','<<post<<','<<cut<<','<<ok<<'\n';
 }
 std::cerr<<passed<<'/'<<count<<" PASS\n";return passed==count?0:1;
}
