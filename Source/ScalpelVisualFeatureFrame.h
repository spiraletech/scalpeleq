#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
namespace scalpel::visualfeatures {
inline constexpr int bands=256;
inline constexpr std::array<float,9> references{174,285,396,417,528,639,741,852,963};
struct Frame {
    std::array<float,bands> tonality{};
    std::array<float,9> referenceConfidence{};
    std::array<float,4> energy{};
    float centroid=.5f,transient=0,rms=0;
    bool valid=false,referencesResolved=false;
};
inline float unit(double x) noexcept {return std::isfinite(x)?float(std::clamp(x,0.,1.)):0.f;}
inline int index(double hz) noexcept {
    return std::clamp(int(std::log(std::max(20.,hz)/20.)/std::log(1000.)*bands),0,bands-1);
}
// Worker-side sidecar. Inputs are the completed, domain-correct FFT magnitudes.
// A 4096-sample Hann frame cannot reliably resolve every simultaneous reference;
// ambiguous peaks and coarse sample rates report no reference confidence.
inline Frame measure(const float* mag,int count,int fft,double rate,double windowSum,double windowEnergy) noexcept {
    Frame out;
    if(!mag||fft<8||count<5||!std::isfinite(rate)||rate<1000||
       !std::isfinite(windowSum)||windowSum<=0||!std::isfinite(windowEnergy)||windowEnergy<=0)return out;
    const int last=std::min(count-1,fft/2);
    const double df=rate/fft,high=std::min(20000.,rate*.5);
    if(high<=20)return out;
    auto m=[&](int k){const float x=mag[std::clamp(k,0,last)];return std::isfinite(x)?std::clamp(double(x),0.,1.e12):0.;};
    double power=0,moment=0;std::array<double,4> powers{};
    for(int k=1;k<=last;++k){
        const double f=k*df;if(f<20||f>high)continue;
        const double a=m(k),p=(k==fft/2?1.:2.)*a*a/(fft*windowEnergy);
        power+=p;moment+=f*p;
        const int region=f<160?0:f<500?1:f<2500?2:3;powers[region]+=p;
    }
    out.valid=true;out.referencesResolved=df<=16.;
    out.rms=unit(std::sqrt(power));
    if(power<=1.e-12)return out;
    out.centroid=unit(std::log(std::max(20.,moment/power)/20.)/std::log(high/20.));
    for(int i=0;i<4;++i)out.energy[i]=unit((10*std::log10(std::max(1.e-16,powers[i]))+72)/66);
    for(int k=3;k+3<=last;++k){
        const double a=m(k);if(a<=m(k-1)||a<m(k+1)||2*a/windowSum<.0001)continue;
        const double left=std::log(std::max(1.e-20,m(k-1))),middle=std::log(std::max(1.e-20,a)),right=std::log(std::max(1.e-20,m(k+1)));
        const double denom=left-2*middle+right;
        if(denom>=-1.e-8)continue;
        const double offset=std::clamp(.5*(left-right)/denom,-.5,.5),f=(k+offset)*df;
        if(f<20||f>high)continue;
        const double surround=std::max({m(k-3),m(k+3),windowSum*1.e-7});
        const float tone=unit((20*std::log10(a/surround)-9)/18);
        if(tone<=0)continue;
        const int center=index(f),lo=index(std::max(20.,f-2*df)),hi=index(std::min(high,f+2*df));
        for(int i=std::max(0,lo);i<=std::min(bands-1,hi);++i){
            const float w=unit(1.-std::abs(i-center)/double(std::max(2,std::max(center-lo,hi-center)+1)));
            out.tonality[i]=std::max(out.tonality[i],tone*w);
        }
        if(!out.referencesResolved)continue;
        // A competing local maximum inside the Hann main lobe makes this
        // estimate ambiguous. Do not assign reference confidence in that case.
        bool ambiguous=false;
        for(int j=std::max(2,k-2);j<=std::min(last-2,k+2);++j)
            if(j!=k&&m(j)>m(j-1)&&m(j)>=m(j+1)&&m(j)>.2*a)ambiguous=true;
        if(ambiguous)continue;
        for(std::size_t i=0;i<references.size();++i){
            const double distance=std::abs(f-references[i]),tolerance=std::min(5.,.40*df);
            if(distance<tolerance)out.referenceConfidence[i]=std::max(out.referenceConfidence[i],tone*unit(1-distance/tolerance));
        }
    }
    return out;
}
}
