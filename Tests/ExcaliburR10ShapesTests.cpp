#include "../Source/ExcaliburCarveFilter.h"
#include <iostream>
#include <cmath>
using namespace excalibur::precision;
int main(){
    unsigned checks=0;auto check=[&](bool v){++checks;if(!v)std::cerr<<"R10 check "<<checks<<" failed\n";return v;};
    for(double sr:{44100.,48000.,96000.,192000.})for(int type=0;type<10;++type)for(int order=0;order<4;++order)
      for(double hz:{20.,100.,1000.,5000.,19000.})for(double q:{.3,1.,10.,96.})for(double gain:{-24.,0.,24.}){
        Bell b;
        if(!check(designType(sr,hz,q,gain,order,type,b)))return 1;
        for(double f:{20.,100.,1000.,5000.,19000.}){
          auto h=transfer(b,std::polar(1.,-2*std::numbers::pi*f/sr));
          if(!check(std::isfinite(std::abs(h))))return 1;
          if(type==9&&!check(std::abs(std::abs(h)-std::pow(10.,gain/20.))<1e-6))return 1;
        }
      }
    for(int type=1;type<10;++type){
        Bell b;if(!check(designType(48000,1000,1.,12.,0,type,b)))return 1;
        const double trim=usesGain(type)?0.:12.;
        const double low=responseDb(b,48000,100)-trim,mid=responseDb(b,48000,1000)-trim,high=responseDb(b,48000,10000)-trim;
        std::cout<<typeNames[(size_t)type]<<": "<<low<<","<<mid<<","<<high<<" dB\n";
        if(type==1&&!check(low>10&&high<1))return 1;
        if(type==2&&!check(low< -18&&high>-.1))return 1;
        if(type==3&&!check(high>10&&low<1))return 1;
        if(type==4&&!check(high< -18&&low>-.1))return 1;
        if(type==5&&!check(mid< -80))return 1;
        if(type==6&&!check(low< -15&&high< -15&&std::abs(mid)<.001))return 1;
        if((type==7||type==8)&&!check(low< -3&&high>3))return 1;
        if(type==9&&!check(std::abs(mid)<1e-6))return 1;
    }
    // Isolated local filter graph matches the parallel tap signal path.
    for(int type=1;type<10;++type){
        Bell b;if(!check(designType(48000,1000,1.,12.,0,type,b)))return 1;
        const auto z=std::polar(1.,-2*std::numbers::pi*1000./48000.);
        const auto h=localContribution(b,48000,500,2000,1.,z);
        if(!check(std::isfinite(std::abs(h))))return 1;
        if(!check(std::abs(localContribution(b,48000,500,2000,0.,z)-Complex(1.))<1e-12))return 1;
    }
    LiveBell live;double peak=0.;
    for(int i=0;i<48000*2;++i){
        if(i%2000==0&&!check(live.configure(48000,1000,1.,12.,(i/2000)%4,(i/2000)%10)))return 1;
        const double y=live.sample(.1*std::sin(i*.11));
        if(!check(std::isfinite(y)))return 1;peak=std::max(peak,std::abs(y));
    }
    std::cout<<checks<<" checks; transition peak "<<peak<<"\n";return peak<10.?0:1;
}
