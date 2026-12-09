#include "../Source/ExcaliburPolyMatrix.h"
#include "../Source/ExcaliburPolyVision.h"
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using excalibur::poly::Matrix;
using prism::bands::v2::Config;
using prism::bands::v2::Engine;
constexpr int band=4;
struct Result{double mid,side;};
Result measure(double rate,std::array<double,4> gains,int carveDomain=-1,double carveGain=0.,int type=0,bool mute=false,bool allSolo=false){
    auto m=std::make_unique<Matrix>();m->prepare(rate);
    const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
    const double hz=std::round(std::sqrt(lo*hi));
    for(int d=0;d<4;++d)for(int b=0;b<7;++b){
        Config c;c.muted=mute&&b==band;
        m->configureBand(d,b,Engine::defaults[b*2],Engine::defaults[b*2+1],c,b==band?gains[(size_t)d]:0.,1.);
    }
    if(carveDomain>=0){
        surgery::CarveConfig c;c.enabled=true;c.hz=hz;c.q=2.;c.gainDb=carveGain;c.filterType=type;
        m->configureCarve(carveDomain,band,0,c);
    }
    if(allSolo)m->setSoloMask(127);
    std::vector<float> l((size_t)(rate*2)),r(l.size());
    double inputM=0,inputS=0;
    for(size_t i=0;i<l.size();++i){
        const double x=.005*std::sin(2.*std::numbers::pi*hz*i/rate);
        const double y=.003*std::cos(2.*std::numbers::pi*hz*i/rate);
        l[i]=float(x+y);r[i]=float(x-y);
        if(i>=size_t(rate)){inputM+=x*x;inputS+=y*y;}
    }
    for(size_t offset=0;offset<l.size();offset+=256)
        m->process(l.data()+offset,r.data()+offset,std::min(size_t(256),l.size()-offset));
    double outM=0,outS=0;
    for(size_t i=(size_t)rate;i<l.size();++i){
        const double a=.5*(l[i]+r[i]),b=.5*(l[i]-r[i]);
        if(!std::isfinite(a)||!std::isfinite(b))return {1.e9,1.e9};
        outM+=a*a;outS+=b*b;
    }
    return {10.*std::log10(std::max(1.e-30,outM)/inputM),10.*std::log10(std::max(1.e-30,outS)/inputS)};
}
bool close(double a,double b,double tolerance=.08){return std::isfinite(a)&&std::abs(a-b)<tolerance;}
}
int main(){
    int measured=0;
    for(double sr:{44100.,48000.,96000.}){
        for(int d=0;d<4;++d){
            std::array<double,4> gains{};gains[(size_t)d]=6.;
            const auto x=measure(sr,gains);
            if(!close(x.mid,d==2?0.:6.)||!close(x.side,d==1?0.:6.)){
                std::cerr<<"R13 MATRIX gain isolation "<<sr<<" "<<d<<" "<<x.mid<<" "<<x.side<<"\n";return 1;
            }
            ++measured;
        }
        const auto x=measure(sr,{2.,-3.,6.,3.});
        if(!close(x.mid,2.)||!close(x.side,11.))return 2;
        ++measured;
        const auto neutral=measure(sr,{});
        if(!close(neutral.mid,0.,.001)||!close(neutral.side,0.,.001))return 3;
        ++measured;
    }
    for(int d=0;d<4;++d){
        const auto x=measure(48000.,{},d,6.);
        if((d==2?!close(x.mid,0.,.01):!close(x.mid,6.,.3))||
           (d==1?!close(x.side,0.,.01):!close(x.side,6.,.3))){
            std::cerr<<"R13 MATRIX CARVE isolation "<<d<<" "<<x.mid<<" "<<x.side<<"\n";return 4;
        }
        ++measured;
    }
    for(int type=0;type<10;++type){
        const auto x=measure(48000.,{},3,-6.,type);
        if(!std::isfinite(x.mid)||!std::isfinite(x.side)||std::abs(x.mid)>200.||std::abs(x.side)>200.)return 5;
        excalibur::poly::Vision v;
        const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
        const double hz=std::round(std::sqrt(lo*hi));
        auto& b=v.stages[3].bands[band];b.configure(48000.,lo,hi,true,0.);
        surgery::CarveConfig c;c.enabled=true;c.hz=hz;c.q=2.;c.gainDb=-6.;c.filterType=type;
        b.configureCarve(48000.,0,c,true);
        const auto h=v.transfer(48000.,std::polar(1.,-2.*std::numbers::pi*hz/48000.));
        const auto target=excalibur::poly::Vision::db(h[0]);
        if(!close(x.mid,target,.3)||!close(x.side,target,.3)){
            std::cerr<<"VISION target versus measured shape "<<type<<" "<<target<<" "<<x.mid<<" "<<x.side<<"\n";return 8;
        }
        ++measured;
    }
    {
        excalibur::poly::Vision v;constexpr std::array<double,4> gains{2.,-3.,6.,3.};
        const double lo=Engine::defaults[band*2],hi=Engine::defaults[band*2+1];
        const double hz=std::round(std::sqrt(lo*hi));
        for(int d=0;d<4;++d)v.stages[(size_t)d].bands[band].configure(48000.,lo,hi,true,gains[(size_t)d]);
        const auto h=v.transfer(48000.,std::polar(1.,-2.*std::numbers::pi*hz/48000.));
        const auto x=measure(48000.,gains);
        if(!close(x.mid,excalibur::poly::Vision::db(h[0]))||!close(x.side,excalibur::poly::Vision::db(h[1])))return 8;
        std::cout<<"VISION ten shape targets and independent combined gain comparison PASS\n";
    }
    const auto muted=measure(48000.,{6.,6.,6.,6.},3,6.,0,true);
    if(muted.mid>-40.||muted.side>-40.){
        std::cerr<<"R13 MATRIX final mute "<<muted.mid<<" "<<muted.side<<"\n";return 6;
    }
    const auto normal=measure(48000.,{2.,-3.,6.,3.}),solo=measure(48000.,{2.,-3.,6.,3.},-1,0.,0,false,true);
    if(!close(normal.mid,solo.mid,.001)||!close(normal.side,solo.side,.001))return 7;
    std::cout<<"R13 MATRIX measured "<<measured<<" gain/neutral/CARVE cases plus final mute and all-solo equivalence PASS\n";
}
