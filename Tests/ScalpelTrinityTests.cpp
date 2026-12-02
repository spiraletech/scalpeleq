// PGA-P04A: test-only fixed-domain authority, exact engine interfaces.
#include "../Source/RootsAudioEngine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <vector>
using namespace prism::bands::v2;
constexpr std::array<int,4> rates{44100,48000,96000,192000};
constexpr std::array<double,8> edges{20,60,120,250,500,2000,6000,20000};
constexpr std::array<const char*,10> names{"EQ+12","EQ-12","MONO","PHASE","LIMIT","176E","CE1B","SIGNED_CARVE","LEGACY_CARVE","COMBINED"};
struct Render {std::vector<float> l,r;};
Render run(int sr,int b,Domain d,int mode,double excitation=1.,double limitDepth=.35){
    Engine engine(sr);
    surgery::CarveEngine signedCarve,legacyCarve;
    const double lo=edges[b],hi=edges[b+1],hz=std::sqrt(lo*hi);
    for(int i=0;i<kNodes;++i){
        auto c=engine.get(i);c.hz=edges[i/2+i%2];c.enabled=true;c.present=true;
        c.domain=i/2==b?d:Domain::stereo;c.muted=false;c.solo=false;c.space=50.;
        c.comp=Compressor::off;c.phase=false;c.limit=0.;
        if(i/2==b){
            c.phase=mode==3||mode==9;c.limit=mode==4||mode==9?limitDepth:0.;
            c.comp=mode==5||mode==9?Compressor::dynamics176E:mode==6?Compressor::dynamicsCE1B:Compressor::off;
            c.compOffsetDb=-9.;c.compRatio=6.;
        }
        engine.config(i,c);
    }
    engine.setSpace(50.);engine.setMono(false);engine.setBandSoloMask(0);
    for(int i=0;i<7;++i){
        engine.setBandTerritoryGain(i,i==b?(mode==0||mode==9?12.:mode==1?-12.:0.):0.);
        engine.setBandTerritoryMono(i,i==b&&(mode==2||mode==9));
        for(auto* c:{&signedCarve,&legacyCarve}){
            c->bounds(i,edges[i],edges[i+1]);c->bandTerritoryEnabled(i,i==b);
            c->bandTerritoryDomain(i,i==b?static_cast<surgery::Channel>(d):surgery::Channel::stereo);
        }
    }
    surgery::CarveConfig c;c.hz=hz;c.q=2.;
    c.channel=d==Domain::mid?surgery::Channel::side:surgery::Channel::mid;
    c.enabled=mode==7||mode==9;c.gainDb=9.;signedCarve.configure(b,0,c);
    c.enabled=mode==8||mode==9;c.gainDb=0.;c.depthDb=9.;legacyCarve.configure(b,0,c);
    signedCarve.prepare(sr);legacyCarve.prepare(sr);engine.prepare(sr);
    const int n=mode==4||mode==-2?sr/2:sr/8;Render out{std::vector<float>(n),std::vector<float>(n)};
    for(int i=0;i<n;++i){
        const double t=double(i)/sr;
        const double m=.24*std::sin(2*std::numbers::pi*hz*t)+.035*std::sin(2*std::numbers::pi*lo*t);
        const double s=.17*std::cos(2*std::numbers::pi*hz*t)+.02*std::cos(2*std::numbers::pi*hi*.9*t);
        out.l[i]=float(excitation*(m+s));out.r[i]=float(excitation*(m-s));
    }
    for(int i=0;i<n;i+=256){
        const auto count=static_cast<std::size_t>(std::min(256,n-i));
        engine.process(out.l.data()+i,out.r.data()+i,count,&signedCarve);
        legacyCarve.processBandSoloMask(out.l.data()+i,out.r.data()+i,count,0);
    }
    return out;
}
int main(){
    constexpr double peakGate=2e-6,rmsGate=1e-6;
    int pass=0,total=0;
    std::cout<<std::setprecision(17)<<"rate,band,domain,mode,untouched_peak,untouched_rms,active_peak,pass\n";
    for(int sr:rates)for(int b=0;b<7;++b)for(Domain d:{Domain::mid,Domain::side}){
        auto ref=run(sr,b,d,-1);
        for(int mode=0;mode<10;++mode){
            // LIMIT needs a signal above its detector threshold. Use an identical
            // high-excitation dry render, retaining the original default depth.
            const auto dry=mode==4?run(sr,b,d,-2,3.):ref;
            auto wet=run(sr,b,d,mode,mode==4?3.:1.);double peak=0,sq=0,active=0;bool finite=true;
            for(std::size_t i=0;i<wet.l.size();++i){
                finite&=std::isfinite(wet.l[i])&&std::isfinite(wet.r[i])&&std::isfinite(dry.l[i])&&std::isfinite(dry.r[i]);
                const double dl=double(wet.l[i])-dry.l[i],dr=double(wet.r[i])-dry.r[i];
                const double u=.5*(d==Domain::mid?dl-dr:dl+dr),a=.5*(d==Domain::mid?dl+dr:dl-dr);
                peak=std::max(peak,std::abs(u));sq+=u*u;active=std::max(active,std::abs(a));
            }
            const double rms=std::sqrt(sq/wet.l.size());
            const bool neutral=mode==3||(mode==2&&d==Domain::mid);
            const bool action=neutral?active<=peakGate:active>1e-5;
            const bool ok=finite&&peak<=peakGate&&rms<=rmsGate&&action;
            ++total;pass+=ok;
            std::cout<<sr<<','<<b+1<<','<<(d==Domain::mid?"MID":"SIDE")<<','<<names[mode]<<','<<peak<<','<<rms<<','<<active<<','<<ok<<'\n';
        }
    }
    // Below-threshold optical leveling must also be neutral. Do not weaken
    // isolation gates or silently discard the original failure evidence.
    int quietPass=0,quietTotal=0;
    for(int sr:rates)for(int b=0;b<7;++b)for(Domain d:{Domain::mid,Domain::side}){
        const auto dry=run(sr,b,d,-2,.01),wet=run(sr,b,d,4,.01);
        double residual=0.;bool finite=true;
        for(std::size_t i=0;i<dry.l.size();++i){
            finite&=std::isfinite(wet.l[i])&&std::isfinite(wet.r[i]);
            residual=std::max({residual,std::abs(double(wet.l[i])-dry.l[i]),std::abs(double(wet.r[i])-dry.r[i])});
        }
        ++quietTotal;quietPass+=finite&&residual<=peakGate;
    }
    std::cerr<<"TRINITY below-threshold LIMIT "<<quietPass<<'/'<<quietTotal<<" PASS\n";
    std::cerr<<"TRINITY fixed-domain isolation "<<pass<<'/'<<total<<" PASS\n";
    return pass==total&&quietPass==quietTotal?0:1;
}
