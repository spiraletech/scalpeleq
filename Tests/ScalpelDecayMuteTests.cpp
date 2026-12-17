#include "../Source/ExcaliburPolyMatrix.h"
#include "../Source/ExcaliburDecayAdapter.h"
#include <iostream>
#include <memory>
#include <vector>

namespace {
using excalibur::poly::Matrix;
using prism::bands::v2::Config;
using prism::bands::v2::Domain;
using prism::bands::v2::Engine;
constexpr int band=4;
constexpr double lo=Engine::defaults[2*band],hi=Engine::defaults[2*band+1];

std::vector<double> render(double rate,Domain mute,bool solo,int stage,bool muted,bool decay){
    auto matrix=std::make_unique<Matrix>();
    matrix->prepare(rate);
    for(int d=0;d<4;++d)for(int b=0;b<7;++b)
        matrix->configureBand(d,b,Engine::defaults[b*2],Engine::defaults[b*2+1],{},0.,1.,false,mute,true);
    matrix->setSoloMask(solo?1u<<band:0u);
    excalibur::orca::NativeDecay track;
    track.prepare(rate);
    std::vector<double> kept;
    const double omega=2.*std::numbers::pi*std::sqrt(lo*hi)/rate;
    for(int offset=0;offset<int(rate*.32);offset+=256){
        Config c;
        c.muted=muted&&offset>=int(rate*.08)&&offset<int(rate*.24);
        for(int d=0;d<4;++d)matrix->configureBand(d,band,lo,hi,c,0.,1.,false,mute,true);
        track.configure(band,lo,hi,int(Matrix::physical(stage)),decay&&Matrix::decayAudible(stage,c.muted,mute));
        float l[256],r[256];
        for(int i=0;i<256;++i){
            const double t=offset+i;
            const double amp=t<rate*.12?.25:.024;
            const double m=amp*std::sin(omega*t),s=amp*.8*std::cos(omega*t);
            l[i]=float(m+s);r[i]=float(m-s);
        }
        for(int d=0;d<4;++d)
            matrix->processStageForDiagnostics(d,l,r,256,d==stage&&track.needsProcessing()?&track:nullptr,true);
        for(int i=0;i<256;++i)
            kept.push_back(.5*(double(l[i])+(mute==Domain::mid?-double(r[i]):double(r[i]))));
    }
    return kept;
}
}

int main(){
    int cases=0;
    for(double rate:{44100.,48000.,96000.})for(bool solo:{false,true})
    for(auto mute:{Domain::mid,Domain::side}){
        const auto dry=render(rate,mute,solo,3,false,false);
        for(int d=0;d<4;++d){
            if(Matrix::decayAudible(d,true,Domain::stereo))return 1;
            if(Matrix::physical(d)==mute){
                if(Matrix::decayAudible(d,true,mute))return 2;
                continue;
            }
            const auto ref=render(rate,mute,solo,d,false,true);
            const auto live=render(rate,mute,solo,d,true,true);
            double error=0.,effect=0.;
            for(size_t i=0;i<live.size();++i){
                if(!std::isfinite(live[i])||!std::isfinite(ref[i])||!std::isfinite(dry[i]))return 3;
                error=std::max(error,std::abs(live[i]-ref[i]));
                if(i>rate*.15&&i<rate*.23)effect=std::max(effect,std::abs(ref[i]-dry[i]));
            }
            if(error>2.e-6||effect<1.e-4){
                std::cerr<<"DECAY rate="<<rate<<" solo="<<solo<<" mute="<<int(mute)
                         <<" stage="<<d<<" error="<<error<<" effect="<<effect<<'\n';
                return 4;
            }
            ++cases;
        }
    }
    std::cout<<cases<<" DECAY partial MUTE and recovery cases passed\n";
}
