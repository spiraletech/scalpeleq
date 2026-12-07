// TRACK R09: actual native Engine seam, known target only.
// No detector, worker, APVTS or UI integration asserted by these tests.
#include "../Source/RootsAudioEngine.h"
#include <iostream>
#include <vector>
#include <complex>
#include <limits>
using namespace prism::bands::v2;
constexpr double pi=std::numbers::pi;
struct SVF {
    double ic1=0.,ic2=0.;
    double band(double x,double g) noexcept {
        constexpr double k=.2;
        const double a1=1/(1+g*(g+k)),v3=x-ic2,v1=a1*(ic1+g*v3),v2=ic2+g*v1;
        ic1=2*v1-ic1;ic2=2*v2-ic2;return k*v1;
    }
};
struct Probe final:TrackDeltaSource {
    double g,cut;int selected;std::array<SVF,4> f{};
    Probe(double rate,int band,bool enabled):g(std::tan(pi*110./rate)),cut(enabled?.2920542156158621:0.),selected(band){}
    void beginSample() noexcept override {}
    TrackDelta delta(int band,const Config&,double m,double s,double am,double as) noexcept override {
        if(band!=selected||cut==0.)return {};
        return {-cut*f[0].band(m,g),-cut*f[1].band(s,g),-cut*f[2].band(am,g),-cut*f[3].band(as,g)};
    }
};
constexpr std::array<double,8> edges{20.,60.,160.,250.,500.,2000.,6000.,20000.};
struct Render {std::vector<float> l,r;};
Render render(int sr,Domain domain,int scenario,bool wet){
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
    Probe p(sr,b,wet&&scenario!=6);
    const int count=sr;
    Render a{std::vector<float>(count),std::vector<float>(count)};
    for(int i=0;i<count;++i){
        const double t=double(i)/sr;
        const double m=.12*std::sin(2*pi*55*t)+.18*std::sin(2*pi*110*t)+.03*std::sin(2*pi*190*t);
        const double s=.09*std::cos(2*pi*55*t)+.14*std::cos(2*pi*110*t)+.025*std::cos(2*pi*190*t);
        a.l[i]=float(m+s);a.r[i]=float(m-s);
    }
    for(int i=0;i<count;i+=127)e.process(a.l.data()+i,a.r.data()+i,std::min(127,count-i),nullptr,wet?&p:nullptr);
    return a;
}
double amplitude(const Render& a,int sr,double hz,bool side){
    std::complex<double> z{};
    for(int i=sr/2;i<sr;++i){
        const double y=.5*(double(a.l[i])+(side?-double(a.r[i]):double(a.r[i])));
        z+=y*std::polar(1.,-2*pi*hz*i/sr);
    }
    return std::abs(z);
}
int main(){
    int pass=0,total=0;
    std::cout<<"rate,domain,scenario,fundamental_db,target_db,neighbor_db,untouched_peak,pass\n";
    for(int sr:{44100,48000,96000,192000})for(Domain domain:{Domain::stereo,Domain::mid,Domain::side})for(int scenario=0;scenario<7;++scenario){
        const auto dry=render(sr,domain,scenario,false),wet=render(sr,domain,scenario,true);
        double untouched=0.,diff=0.;bool finite=true;
        for(int i=sr/2;i<sr;++i){
            const double dl=double(wet.l[i])-dry.l[i],dr=double(wet.r[i])-dry.r[i];
            diff=std::max({diff,std::abs(dl),std::abs(dr)});
            if(domain!=Domain::stereo)untouched=std::max(untouched,std::abs(.5*(domain==Domain::mid?dl-dr:dl+dr)));
            finite &= std::isfinite(wet.l[i])&&std::isfinite(wet.r[i]);
        }
        const auto db=[&](double hz,bool side){return 20*std::log10(std::max(1.e-20,amplitude(wet,sr,hz,side))/std::max(1.e-20,amplitude(dry,sr,hz,side)));};
        const bool side=domain==Domain::side;
        const double f=db(55,side),h=db(110,side),n=db(190,side);
        bool ok=finite&&untouched<=2.e-7;
        if(scenario<=1){
            ok &= std::abs(f)<.15&&h>=-3.1&&h<=-2.9&&std::abs(n)<.25;
            if(domain==Domain::stereo)ok &= std::abs(db(55,true))<.15&&db(110,true)>=-3.1&&db(110,true)<=-2.9&&std::abs(db(190,true))<.25;
        }else ok &= diff<=2.e-7;
        ++total;pass+=ok;
        std::cout<<sr<<','<<int(domain)<<','<<scenario<<','<<f<<','<<h<<','<<n<<','<<untouched<<','<<ok<<'\n';
    }
    std::cerr<<"TRACK R09 native fixed-target route "<<pass<<'/'<<total<<" PASS\n";
    return pass==total?0:1;
}
