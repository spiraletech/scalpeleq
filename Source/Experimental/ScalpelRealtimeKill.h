#pragma once
// WP09D.27 candidate. 8th-order analog elliptic prototype, transformed
// into a 16-pole digital rejection stage with inclusive stop edges.
// No lookahead, delay line, heap allocation or MONO dependency.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace scalpel::experimental {
class RealtimeKill {
    using C=std::complex<double>;
    struct Section {double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;};
    std::array<Section,8> sections_{};
public:
    bool configure(double sr,double low,double high) noexcept {
        if(!std::isfinite(sr)||!std::isfinite(low)||!std::isfinite(high)||
           sr<8000||low<20||high>std::min(20000.,sr*.49)||high<=low)return false;
        // scipy.signal.ellipap(8,0.1,72), conjugate representatives.
        constexpr std::array<C,4> poles{{
            {-0.39448047470048303,0.26988816572011382},
            {-0.26717793090546094,0.69776975510181805},
            {-0.13276797465491222,0.92976309020250336},
            {-0.038205961626412925,1.0213235253756856}}};
        constexpr std::array<double,4> zeros{5.4479835649270152,2.0345561619142347,
            1.473362698451012,1.316825353195598};
        const double two=2*sr,wl=two*std::tan(std::numbers::pi*low/sr),
            wh=two*std::tan(std::numbers::pi*high/sr),w02=wl*wh;
        // The analog stopband begins at 1.3008380826, not its pass edge 1.
        const double bw=1.3008380826012227*(wh-wl);
        std::array<C,8> dp{},dz{};int np=0,nz=0;
        const auto map=[&](C root,std::array<C,8>& dest,int& count){
            const auto half=bw/(2.*root),delta=std::sqrt(half*half-w02);
            for(auto a:{half+delta,half-delta}){
                const auto d=(two+a)/(two-a);
                if(d.imag()>0&&count<8)dest[(size_t)count++]=d;
            }
        };
        for(auto p:poles){map(p,dp,np);map(std::conj(p),dp,np);}
        for(auto z:zeros){map(C{0,z},dz,nz);map(C{0,-z},dz,nz);}
        if(np!=8||nz!=8)return false;
        std::sort(dp.begin(),dp.end(),[](C a,C b){return std::abs(a)<std::abs(b);});
        std::array<Section,8> next{};std::array<bool,8> used{};
        for(size_t i=0;i<8;++i){
            const auto p=dp[i];if(std::abs(p)>=1)return false;
            size_t j=0;double distance=1.e100;
            for(size_t k=0;k<8;++k)if(!used[k]&&std::abs(std::arg(dz[k])-std::arg(p))<distance){
                distance=std::abs(std::arg(dz[k])-std::arg(p));j=k;
            }
            used[j]=true;const auto z=dz[j];auto& s=next[i];
            s.a1=-2*p.real();s.a2=std::norm(p);
            // Per-section DC normalization. Use norm(1-root) to avoid
            // cancellation when bass poles/zeros approach z=1.
            s.b0=std::norm(1.-p)/std::norm(1.-z);
            s.b1=-2*z.real()*s.b0;s.b2=std::norm(z)*s.b0;
            if(!std::isfinite(s.b0)||s.b0<=0)return false;
        }
        sections_=next;return true;
    }
    double sample(double x) noexcept {
        for(auto& s:sections_){const double y=s.b0*x+s.z1;
            s.z1=s.b1*x-s.a1*y+s.z2;s.z2=s.b2*x-s.a2*y;x=y;}
        return x;
    }
    C response(double sr,double hz)const noexcept{
        const C z=std::polar(1.,-2*std::numbers::pi*hz/sr),zz=z*z;C h=1.;
        for(const auto& s:sections_)h*=(s.b0+s.b1*z+s.b2*zz)/(1.+s.a1*z+s.a2*zz);
        return h;
    }
};
// Fixed-size two-bank transition, no changed coefficients applied to old
// recursive state. This is diagnostic only; transient leakage is measured.
class MovingRealtimeKill {
    std::array<RealtimeKill,2> banks_{};RealtimeKill pending_{};
    int current_=0,position_=0,length_=1;bool prepared_=false,fading_=false,queued_=false;
    double sr_=0,lo_=0,hi_=0;
    void begin()noexcept{banks_[1-current_]=pending_;position_=0;fading_=true;queued_=false;}
public:
    bool configure(double sr,double lo,double hi)noexcept{
        if(prepared_&&sr==sr_&&lo==lo_&&hi==hi_)return true;
        RealtimeKill next;if(!next.configure(sr,lo,hi))return false;
        if(!prepared_||sr!=sr_){banks_[0]=next;current_=0;fading_=queued_=false;prepared_=true;
            length_=std::max(1,(int)std::lround(.020*sr));}
        else{pending_=next;queued_=true;if(!fading_)begin();}
        sr_=sr;lo_=lo;hi_=hi;return true;
    }
    double sample(double x)noexcept{
        if(!prepared_)return x;
        if(!fading_&&queued_)begin();
        const double a=banks_[current_].sample(x);if(!fading_)return a;
        const double b=banks_[1-current_].sample(x),mix=.5-.5*std::cos(std::numbers::pi*position_/length_);
        const double y=std::lerp(a,b,mix);
        if(++position_>length_){current_=1-current_;fading_=false;}
        return y;
    }
};
}
