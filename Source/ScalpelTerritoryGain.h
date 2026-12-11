#pragma once
// Flat interior BAND level. CARVE retains its independent peaking biquad.
// A Butterworth shelving prototype is transformed through
// s -> (s*s + low*high) / ((high-low)*s), then bilinear transformed.
// The normalized magnitude squared is (u^(2N)+G)/(u^(2N)+1/G).
// Thus the center reaches the requested dB, either boundary is half
// that dB, and the exterior tends to unity. Finite transition shoulders
// are intentional.
#include "ScalpelBandGain.h"
#include <array>
#include <bit>
#include <cstdint>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define SCALPEL_TERRITORY_SSE2 1
#endif

namespace scalpel::bands {
// Prepared only when the territory bounds or sample rate change.
struct TerritoryGainGeometry {
    static constexpr int order=16;
    bool valid=false;
    double width=0.,centerSquared=0.;
    std::array<std::complex<double>,order/2> roots{};
    void configure(double rate,double low,double high) noexcept {
        const double limit=std::min(20000.0,rate*.49);
        low=std::clamp(low,20.0,limit);
        high=std::clamp(high,20.0,limit);
        valid=high>low;
        if(!valid)return;
        const double lower=std::tan(std::numbers::pi*low/rate);
        const double upper=std::tan(std::numbers::pi*high/rate);
        width=upper-lower;centerSquared=lower*upper;
        for(int k=0;k<order/2;++k)
            roots[(size_t)k]=std::polar(1.0,std::numbers::pi*(2*k+order+1)/(2*order));
    }
};
struct TerritoryGainResponse {
    static constexpr int order=TerritoryGainGeometry::order;
    std::array<GainResponse,order> sections{};

    TerritoryGainResponse() noexcept = default;
    TerritoryGainResponse(double rate,double low,double high,double db) noexcept {
        if(db==0.0)return;
        const double limit=std::min(20000.0,rate*.49);
        low=std::clamp(low,20.0,limit);
        high=std::clamp(high,20.0,limit);
        if(high<=low)return;
        const double lower=std::tan(std::numbers::pi*low/rate);
        const double upper=std::tan(std::numbers::pi*high/rate);
        const double width=upper-lower,centerSquared=lower*upper;
        const double radius=std::pow(10.0,std::clamp(db,-60.0,60.0)/(40.0*order));
        int section=0;
        for(int k=0;k<order/2;++k){
            const auto root=std::polar(1.0,std::numbers::pi*(2*k+order+1)/(2*order));
            const auto split=[&](std::complex<double> prototype){
                const auto half=prototype*(width*.5);
                const auto delta=std::sqrt(half*half-centerSquared);
                return std::array<std::complex<double>,2>{half+delta,half-delta};
            };
            const auto zeros=split(root*radius),poles=split(root/radius);
            for(int side=0;side<2;++side){
                const auto analogZero=zeros[(size_t)side],analogPole=poles[(size_t)side];
                const auto zero=(1.0+analogZero)/(1.0-analogZero);
                const auto pole=(1.0+analogPole)/(1.0-analogPole);
                auto& s=sections[(size_t)section++];
                // Stable normalization at Nyquist, without subtracting
                // nearly equal DC coefficients on very low/narrow bands.
                s.b0=std::norm(1.0-analogZero)/std::norm(1.0-analogPole);
                s.b1=-2.0*zero.real()*s.b0;s.b2=std::norm(zero)*s.b0;
                s.a1=-2.0*pole.real();s.a2=std::norm(pole);
            }
        }
    }
    TerritoryGainResponse(const TerritoryGainGeometry& geometry,double db) noexcept {
        if(db==0.0||!geometry.valid)return;
        const double width=geometry.width,centerSquared=geometry.centerSquared;
        const double radius=std::pow(10.0,std::clamp(db,-60.0,60.0)/(40.0*order));
        int section=0;
        for(int k=0;k<order/2;++k){
            const auto root=geometry.roots[(size_t)k];
            const auto split=[&](std::complex<double> prototype){
                const auto half=prototype*(width*.5);
                const auto delta=std::sqrt(half*half-centerSquared);
                return std::array<std::complex<double>,2>{half+delta,half-delta};
            };
            const auto zeros=split(root*radius),poles=split(root/radius);
            for(int side=0;side<2;++side){
                const auto analogZero=zeros[(size_t)side],analogPole=poles[(size_t)side];
                const auto zero=(1.0+analogZero)/(1.0-analogZero);
                const auto pole=(1.0+analogPole)/(1.0-analogPole);
                auto& s=sections[(size_t)section++];
                s.b0=std::norm(1.0-analogZero)/std::norm(1.0-analogPole);
                s.b1=-2.0*zero.real()*s.b0;s.b2=std::norm(zero)*s.b0;
                s.a1=-2.0*pole.real();s.a2=std::norm(pole);
            }
        }
    }
    std::complex<double> transfer(std::complex<double> z) const noexcept {
        std::complex<double> h=1.0;
        for(const auto& s:sections)h*=s.transfer(z);
        return h;
    }
};

// Bounded instance-local exact coefficient memoization. No approximation,
 // shared filter state, allocation or synchronization. Rate changes clear it;
 // frequency geometry and smoothed gain form the complete remaining key.
class TerritoryGainCache {
public:
    void reset() noexcept {for(auto& bank:entries_)for(auto& e:bank)e.valid=false;}
    const TerritoryGainResponse& get(int band,double low,double high,double db,
                                   const TerritoryGainGeometry& geometry) noexcept {
        auto hash=[](double x){
            auto v=std::bit_cast<std::uint64_t>(x);
            v^=v>>33;v*=0xff51afd7ed558ccdULL;v^=v>>33;return v;
        };
        auto& e=entries_[(size_t)band][(hash(db)^hash(low)^hash(high))&63u];
        if(!e.valid||e.low!=low||e.high!=high||e.db!=db){
            e.response=TerritoryGainResponse(geometry,db);
            e.low=low;e.high=high;e.db=db;e.valid=true;
        }
        return e.response;
    }
private:
    struct Entry {
        TerritoryGainResponse response{};
        double low=0.,high=0.,db=0.;
        bool valid=false;
    };
    std::array<std::array<Entry,64>,7> entries_{};
};

class TerritoryGainFilter {
public:
    void setResponse(const TerritoryGainResponse& response) noexcept {response_=response;}
    double sample(double value) noexcept {
        for(size_t i=0;i<states_.size();++i){
            const auto& c=response_.sections[i];auto& s=states_[i];
            const double next=c.b0*value+s[0];
            s[0]=c.b1*value-c.a1*next+s[1];s[1]=c.b2*value-c.a2*next;
            value=next;
        }
        return value;
    }
    void reset() noexcept {for(auto& s:states_)s={};}
private:
    TerritoryGainResponse response_{};
    std::array<std::array<double,2>,TerritoryGainResponse::order> states_{};
};
// Two independent double-precision channels; identical coefficients and
// DF-II recurrence. No horizontal mixing, reduced order or FMA.
class TerritoryGainPair {
public:
    void setResponse(const TerritoryGainResponse& response) noexcept {
#if defined(SCALPEL_TERRITORY_SSE2)
        for(size_t i=0;i<sections_.size();++i){
            const auto& c=response.sections[i];auto& p=sections_[i];
            p.b0=_mm_set1_pd(c.b0);p.b1=_mm_set1_pd(c.b1);p.b2=_mm_set1_pd(c.b2);
            p.a1=_mm_set1_pd(c.a1);p.a2=_mm_set1_pd(c.a2);
        }
#else
        left_.setResponse(response);right_.setResponse(response);
#endif
    }
    void sample(double& left,double& right) noexcept {
#if defined(SCALPEL_TERRITORY_SSE2)
        __m128d v=_mm_set_pd(right,left);
        for(auto& p:sections_){
            const auto next=_mm_add_pd(_mm_mul_pd(p.b0,v),p.z1);
            p.z1=_mm_add_pd(_mm_sub_pd(_mm_mul_pd(p.b1,v),_mm_mul_pd(p.a1,next)),p.z2);
            p.z2=_mm_sub_pd(_mm_mul_pd(p.b2,v),_mm_mul_pd(p.a2,next));
            v=next;
        }
        alignas(16) double out[2];_mm_store_pd(out,v);left=out[0];right=out[1];
#else
        left=left_.sample(left);right=right_.sample(right);
#endif
    }
    void reset() noexcept {
#if defined(SCALPEL_TERRITORY_SSE2)
        for(auto& p:sections_){p.z1=_mm_setzero_pd();p.z2=_mm_setzero_pd();}
#else
        left_.reset();right_.reset();
#endif
    }
private:
#if defined(SCALPEL_TERRITORY_SSE2)
    struct alignas(16) Section {
        __m128d b0{},b1{},b2{},a1{},a2{},z1{},z2{};
    };
    std::array<Section,TerritoryGainResponse::order> sections_{};
#else
    TerritoryGainFilter left_,right_;
#endif
};
} // namespace scalpel::bands
#if defined(SCALPEL_TERRITORY_SSE2)
#undef SCALPEL_TERRITORY_SSE2
#endif
