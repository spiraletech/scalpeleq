#pragma once
#include "../Research/SCALPEL_PLUS_2_VISUAL_ENGINE_R01/VisualEngine.h"
#include "ScalpelAnalyzerHealth.h"
namespace scalpel::visual2::native {
inline constexpr unsigned defaultColour=0x85878d;
inline RGB customColour(RGB graphite,unsigned selected) noexcept {
    if(selected==defaultColour)return graphite;
    auto c=rgb(selected);
    const float gain=std::clamp(luma(graphite)/.65f,.12f,1.15f);
    return {unit(c.r*gain),unit(c.g*gain),unit(c.b*gain)};
}
// REACTIVE chemistry updates at most 30 Hz from settled, fresh publications.
// The native PRISMATICA coverage, lighting and calibrated luma stay authoritative.
class ReactiveMaterial {
    Engine engine_;
    bool valid_=false,active_=false,wasFrozen_=false;
    std::uint64_t epoch_=0,route_=0,first_=0;
    double last_=-1.;
public:
    bool update(const Bands& bars,const scalpel::analysis::AnalyzerFrameContext& context,
                bool selected,bool frozen,bool fresh,bool reduced,double now) {
        const bool old=valid_;
        if(!selected){active_=false;valid_=false;wasFrozen_=false;return old;}
        if(frozen){wasFrozen_=true;return false;}
        const bool entered=!active_||wasFrozen_;
        active_=true;wasFrozen_=false;
        if(!fresh||!context.visualFeatures.valid){valid_=false;return old;}
        const bool changed=entered||!valid_||epoch_!=context.epoch||route_!=context.routing.token;
        if(!changed&&(first_==context.first||now-last_<1./30.))return false;
        Frame f;f.current=true;f.epoch=context.epoch;f.route=context.routing.token;
        f.sequence=context.first;f.publicationSeconds=context.publicationSeconds;
        f.measured=bars;f.display=bars;
        const auto& a=context.visualFeatures;f.tonality=a.tonality;f.energy=a.energy;
        f.referenceConfidence=a.referencesResolved?a.referenceConfidence:std::array<float,9>{};
        f.centroid=a.centroid;f.transient=a.transient;f.rms=a.rms;
        Settings s;s.mode=Mode::Reactive;s.reducedMotion=reduced;
        engine_.update(f,s,now);
        epoch_=context.epoch;route_=context.routing.token;first_=context.first;last_=now;
        valid_=true;return true;
    }
    bool valid()const noexcept{return valid_;}
    RGB chromaAt(float u,float d)const{return engine_.preparedChroma(u,d);}
};
// Presentation-only. No transport or FFT ownership and no contour deformation.
class PhantomMotion {
    Bands motion_{},ignition_{},short_{};
    bool active_=false,wasFrozen_=false,have_=false;
    std::uint64_t epoch_=0,route_=0;
    double last_=-1.;
    static float step(float old,float target,float dt,float attack,float release) noexcept {
        return unit(old+(target-old)*(-std::expm1(-dt/(target>old?attack:release))));
    }
public:
    bool update(const Bands& bars,bool selected,bool frozen,bool reduced,bool fresh,
                std::uint64_t epoch,std::uint64_t route,double now,float transient) noexcept {
        if(!selected){active_=false;return false;}
        const bool entered=!active_;
        if(entered){motion_.fill(0);ignition_.fill(0);short_.fill(0);have_=false;last_=now;}
        active_=true;
        if(frozen){wasFrozen_=true;last_=now;return entered;}
        const float dt=wasFrozen_?0.f:float(std::clamp(now-last_,0.,.1));
        wasFrozen_=false;last_=now;
        if(fresh&&(!have_||epoch!=epoch_||route!=route_)){
            motion_.fill(0);ignition_.fill(0);epoch_=epoch;route_=route;have_=true;
        }
        if(fresh)for(int i=0;i<N;++i){
            float sum=0;
            for(int k=-2;k<=2;++k)sum+=unit((db(bars[std::clamp(i+k,0,N-1)])+90)/90);
            short_[i]=sum/5;
        }
        const auto old=motion_,oldIgnition=ignition_;
        for(int i=0;i<N;++i){
            const float u=(i+.5f)/N,power=fresh?unit((db(bars[i])+72)/66):0;
            const float bass=1-smooth((u-.17f)/.24f);
            const float neighbor=.5f*(old[std::max(0,i-1)]+old[std::min(N-1,i+1)]);
            const float target=fresh?unit(.82f*power*(.25f+.75f*bass)+.18f*neighbor):0.f;
            motion_[i]=reduced?0:step(old[i],target,dt,.12f,.78f);
            ignition_[i]=reduced?0:step(oldIgnition[i],fresh?power*unit(transient):0,dt,.065f,.28f);
        }
        return entered||old!=motion_||oldIgnition!=ignition_;
    }
    float motion(int i)const noexcept{return motion_[std::clamp(i,0,N-1)];}
    RGB shade(float u,float d,float rawDb)const noexcept {
        d=unit(d);
        const float local=have_?sample(short_,u):unit((db(rawDb)+90)/90);
        const float arch=std::sin(std::numbers::pi_v<float>*d),flow=sample(motion_,u),flash=sample(ignition_,u);
        const float dc=.61f+.12f*(1-local)-.16f*flow*arch;
        const float q=std::exp(-.5f*std::pow((d-dc)/(.24f+.08f*local),2));
        const float q2=std::exp(-.5f*std::pow((d-.36f+.07f*flow*arch)/.26f,2));
        const float chamber=unit(.35f+.65f*local);
        const float t=unit(.23f+.27f*local+.61f*q*chamber+.09f*flow*arch+.07f*flash*arch);
        auto c=mix(ramp(phantom,t),rgb(phantom[3]),.115f*q2*(.55f+.45f*arch));
        return c*std::lerp(.90f+.10f*(.5f+.5f*q2)*arch*arch,1.f,smooth((d-.66f)/.24f));
    }
};
}
