// TRACK R10: actual native Engine seam, adaptive target and telemetry.
// Deterministic offline scheduling only; no live worker, APVTS or UI integration asserted.
#include "../Source/Experimental/ScalpelNativeTrack.h"
#include <iostream>
#include <vector>
#include <complex>
#include <limits>
using namespace prism::bands::v2;
constexpr double pi=std::numbers::pi;
constexpr std::array<double,8> edges{20.,60.,160.,250.,500.,2000.,6000.,20000.};
struct Render {std::vector<float> l,r;};
Render render(int sr,Domain domain,int scenario,bool wet,double fundamental, bool& telemetryOk){
    Engine e(sr);
    constexpr int b=1;
    for(int n=0;n<kNodes;++n){
        auto c=e.get(n);c.hz=edges[n/2+n%2];c.domain=n/2==b?domain:Domain::stereo;
        c.present=!(n/2==b&&scenario==4);c.enabled=!(n/2==b&&scenario==3);
        c.muted=n/2==b&&scenario==5;c.comp=Compressor::off;c.phase=false;c.limit=0.;c.space=50.;
        e.config(n,c);
    }
    e.prepare(sr);e.setSpace(50.);e.setMono(false);
    if(scenario==1)e.setBandSoloMask(1u<<b);
    if(scenario==2)e.setBandSoloMask(1u<<2);
    implant::NativeTrack p(sr,true);
    p.configure(b,edges[b],edges[b+1],int(domain),scenario!=3,scenario!=4,scenario==5,wet&&scenario!=6);
    const int count=sr*2;
    Render a{std::vector<float>(count),std::vector<float>(count)};
    for(int i=0;i<count;++i){
        const double t=double(i)/sr;
        const double m=.12*std::sin(2*pi*fundamental*t)+.18*std::sin(4*pi*fundamental*t)+.03*std::sin(2*pi*190*t);
        const double s=.09*std::cos(2*pi*fundamental*t)+.14*std::cos(4*pi*fundamental*t)+.025*std::cos(2*pi*190*t);
        a.l[i]=float(m+s);a.r[i]=float(m-s);
    }
    for(int i=0;i<count;i+=127)e.process(a.l.data()+i,a.r.data()+i,std::min(127,count-i),nullptr,wet?&p:nullptr);
    if(wet&&scenario<=1){
        const auto t=p.snapshotAudioOnly(b);
        telemetryOk=t.fresh&&std::abs(t.fundamental-fundamental)<1.0&&std::abs(t.center-2*fundamental)<2.0&&t.nominalCutDb<-2.7&&t.nominalCutDb>=-3.00001;
    }
    return a;
}
double amplitude(const Render& a,int sr,double hz,bool side){
    std::complex<double> z{};
    for(int i=sr;i<2*sr;++i){
        const double y=.5*(double(a.l[i])+(side?-double(a.r[i]):double(a.r[i])));
        z+=y*std::polar(1.,-2*pi*hz*i/sr);
    }
    return std::abs(z);
}
int main(){
    int pass=0,total=0;
    std::cout<<"rate,domain,fundamental,scenario,fundamental_db,target_db,neighbor_db,untouched_peak,pass\n";
    for(int sr:{44100,48000,96000,192000})for(Domain domain:{Domain::stereo,Domain::mid,Domain::side})for(double fundamental:{55.,70.})for(int scenario=0;scenario<7;++scenario){
        bool telemetryOk=true;
        const auto dry=render(sr,domain,scenario,false,fundamental,telemetryOk),wet=render(sr,domain,scenario,true,fundamental,telemetryOk);
        double untouched=0.,diff=0.;bool finite=true;
        for(int i=sr;i<2*sr;++i){
            const double dl=double(wet.l[i])-dry.l[i],dr=double(wet.r[i])-dry.r[i];
            diff=std::max({diff,std::abs(dl),std::abs(dr)});
            if(domain!=Domain::stereo)untouched=std::max(untouched,std::abs(.5*(domain==Domain::mid?dl-dr:dl+dr)));
            finite &= std::isfinite(wet.l[i])&&std::isfinite(wet.r[i]);
        }
        const auto db=[&](double hz,bool side){return 20*std::log10(std::max(1.e-20,amplitude(wet,sr,hz,side))/std::max(1.e-20,amplitude(dry,sr,hz,side)));};
        const bool side=domain==Domain::side;
        const double f=db(fundamental,side),h=db(2*fundamental,side),n=db(190,side);
        bool ok=finite&&telemetryOk&&untouched<=2.e-7;
        if(scenario<=1){
            ok &= std::abs(f)<.15&&h>=-3.1&&h<=-2.9&&std::abs(n)<.25;
            if(domain==Domain::stereo)ok &= std::abs(db(fundamental,true))<.15&&db(2*fundamental,true)>=-3.1&&db(2*fundamental,true)<=-2.9&&std::abs(db(190,true))<.25;
        }else ok &= diff<=2.e-7;
        ++total;pass+=ok;
        std::cout<<sr<<','<<int(domain)<<','<<fundamental<<','<<scenario<<','<<f<<','<<h<<','<<n<<','<<untouched<<','<<ok<<'\n';
    }
    std::cerr<<"TRACK R10 native adaptive route "<<pass<<'/'<<total<<" PASS\n";
    return pass==total?0:1;
}
