#pragma once
// AURA BALANCE: post-output stereo K-weighted measurement only.
// No audio samples are changed. Integrated gating is a separate stage.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
namespace scalpel::loudness {
constexpr float floorDb=-144.f;
struct Coefficients {
    double b0=1,b1=0,b2=0,a1=0,a2=0;
};
inline Coefficients shelf(double rate) noexcept {
    const double k=std::tan(std::numbers::pi*1681.974450955533/rate);
    constexpr double q=.7071752369554196;
    const double vh=std::pow(10.,3.999843853973347/20.);
    const double vb=std::pow(vh,.4996667741545416);
    const double a=1+k/q+k*k;
    return {(vh+vb*k/q+k*k)/a,2*(k*k-vh)/a,(vh-vb*k/q+k*k)/a,
        2*(k*k-1)/a,(1-k/q+k*k)/a};
}
inline Coefficients rlb(double rate) noexcept {
    const double k=std::tan(std::numbers::pi*38.13547087602444/rate);
    constexpr double q=.5003270373238773;
    const double a=1+k/q+k*k;
    return {1.,-2.,1.,2*(k*k-1)/a,(1-k/q+k*k)/a};
}
struct Biquad {
    Coefficients c{};
    double z1=0,z2=0;
    double tick(double x) noexcept {
        const double y=c.b0*x+z1;
        z1=c.b1*x-c.a1*y+z2;z2=c.b2*x-c.a2*y;return y;
    }
};
class StereoWeighting {
public:
    void prepare(double rate) noexcept {
        for(unsigned i=0;i<2;++i){shelf_[i]={shelf(rate)};rlb_[i]={rlb(rate)};}
    }
    double energy(float left,float right) noexcept {
        const double l=rlb_[0].tick(shelf_[0].tick(left));
        const double r=rlb_[1].tick(shelf_[1].tick(right));
        return l*l+r*r;
    }
private:
    std::array<Biquad,2> shelf_{},rlb_{};
};
inline float toLufs(double e) noexcept {
    if(!(e>0.)||!std::isfinite(e))return floorDb;
    return static_cast<float>(std::max(static_cast<double>(floorDb),-.691+10.*std::log10(e)));
}
struct WindowReading {float momentary=floorDb,shortTerm=floorDb;bool momentaryValid=false,shortValid=false;};
class Windows {
public:
    void prepare(double rate) noexcept {
        *this={};
        // 100 ms exact at ordinary audio sample rates. Reject exotic
        // fractional boundaries instead of presenting approximate windows.
        if(std::isfinite(rate)&&rate>=8000.&&rate<=768000.&&
           std::floor(rate)==rate&&static_cast<int>(rate)%10==0)
            blockSize_=static_cast<int>(rate)/10;
    }
    bool accept(double energy) noexcept {
        if(blockSize_==0)return false;
        if(!std::isfinite(energy)||energy<0.){
            blocks_.fill(0);count_=write_=partialCount_=0;partial_=0;reading_={};return true;
        }
        partial_+=energy;
        if(++partialCount_<blockSize_)return false;
        blocks_[write_]=partial_/blockSize_;
        write_=(write_+1)%30;count_=std::min(30,count_+1);
        partial_=0;partialCount_=0;
        reading_.momentaryValid=count_>=4;
        reading_.shortValid=count_==30;
        reading_.momentary=reading_.momentaryValid?toLufs(mean(4)):floorDb;
        reading_.shortTerm=reading_.shortValid?toLufs(mean(30)):floorDb;
        return true;
    }
    WindowReading reading() const noexcept {return reading_;}
private:
    double mean(int n) const noexcept {
        double sum=0;
        for(int i=0;i<n;++i)sum+=blocks_[(write_+29-i)%30];
        return sum/n;
    }
    std::array<double,30> blocks_{};
    int blockSize_=0,count_=0,write_=0,partialCount_=0;
    double partial_=0;
    WindowReading reading_{};
};
}
