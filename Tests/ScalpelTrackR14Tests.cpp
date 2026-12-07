// TRACK R14: factory sub/bass ranges, moved territories, and armed dry behavior.
#include "../Source/Experimental/ScalpelNativeTrack.h"
#include <iostream>
#include <complex>
using namespace implant;
struct Fixture{double lo,hi,f,ratio;int band;bool active;};
int main(){
    constexpr Fixture fixtures[]{
      {20,60,25,1.5,0,true},{20,60,26,1.5,0,true},
      {60,120,35,1.5,1,true},{60,120,45,1.5,1,true},{60,120,55,1.5,1,true},
      {20,60,55,1.5,0,false},{60,120,25,1.5,1,false},
      {120,250,70,1.5,2,true},{500,2000,55,1.5,3,false},
      {20,60,25,0,0,false},{60,120,55,0,1,false},
      {20,120,25,1.5,4,true},{20,120,55,1.5,5,true}
    };
    int pass=0,total=0;
    for(int rate:{44100,48000,96000,192000})for(int domain:{0,1,2})for(auto f:fixtures){
        NativeTrack track(rate,true);track.configure(f.band,f.lo,f.hi,domain,true,true,false,true);
        C df{},dh{},wf{},wh{};double diff=0,protectedError=0;
        prism::bands::v2::Config config;config.domain=static_cast<prism::bands::v2::Domain>(domain);
        for(int i=0;i<2*rate;++i){
            double t=double(i)/rate,p=2*pi*f.f*t;
            double m=.12*std::sin(p)+.12*f.ratio*std::sin(2*p),s=.09*std::cos(p)+.09*f.ratio*std::cos(2*p);
            track.beginSample();auto d=track.delta(f.band,config,m,s,m,s);
            if(i<rate)continue;
            const double a=domain==2?s:m,b=a+(domain==2?d.normalSide:d.normalMid);
            df+=a*std::polar(1.,-p);dh+=a*std::polar(1.,-2*p);
            wf+=b*std::polar(1.,-p);wh+=b*std::polar(1.,-2*p);
            diff=std::max({diff,std::abs(d.normalMid),std::abs(d.normalSide)});
            if(domain==1)protectedError=std::max(protectedError,std::abs(d.normalSide));
            if(domain==2)protectedError=std::max(protectedError,std::abs(d.normalMid));
        }
        auto q=track.snapshotAudioOnly(f.band);
        double fundamentalDb=20*std::log10(std::abs(wf)/std::abs(df));
        double harmonicDb=f.ratio>0?20*std::log10(std::abs(wh)/std::abs(dh)):0.;
        bool ok=protectedError==0&&std::isfinite(fundamentalDb)&&
          (f.active?(q.fresh&&std::abs(q.fundamental-f.f)<1.0&&std::abs(q.center-2*f.f)<2.0&&
           std::abs(fundamentalDb)<.15&&harmonicDb>=-3.1&&harmonicDb<=-2.7):diff<1e-9);
        ++total;pass+=ok;
        std::cout<<"TRACK R14 "<<rate<<" domain="<<domain<<" band="<<f.band+1<<" f="<<f.f
                 <<" ratio="<<f.ratio<<" center="<<q.center<<" fundamental_db="<<fundamentalDb
                 <<" harmonic_db="<<harmonicDb<<" delta="<<diff<<" pass="<<ok<<'\n';
    }
    std::cout<<"TRACK R14 "<<pass<<"/"<<total<<" PASS\n";
    return pass==total?0:1;
}
