#pragma once
// AURA BALANCE: post-output stereo K-weighted measurement only.
// No audio samples are changed. Integrated gating runs off the audio thread.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <atomic>
#include <vector>
#include <cstddef>
#include <bit>
#include <limits>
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
        if(!std::isfinite(left)||!std::isfinite(right))return invalidate();
        const double l=rlb_[0].tick(shelf_[0].tick(left));
        const double r=rlb_[1].tick(shelf_[1].tick(right));
        const double e=l*l+r*r;
        return std::isfinite(e)?e:invalidate();
    }
private:
    double invalidate() noexcept {
        for(auto* stages:{&shelf_,&rlb_})
            for(auto& stage:*stages)stage.z1=stage.z2=0.;
        return std::numeric_limits<double>::quiet_NaN();
    }
    std::array<Biquad,2> shelf_{},rlb_{};
};
inline float toLufs(double e) noexcept {
    if(!(e>0.)||!std::isfinite(e))return floorDb;
    return static_cast<float>(std::max(static_cast<double>(floorDb),-.691+10.*std::log10(e)));
}
struct WindowReading {float momentary=floorDb,shortTerm=floorDb;bool momentaryValid=false,shortValid=false;double momentaryEnergy=0.;};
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
        reading_.momentaryEnergy=reading_.momentaryValid?mean(4):0.;
        reading_.momentary=reading_.momentaryValid?toLufs(reading_.momentaryEnergy):floorDb;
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

// Two independent single-writer publications. The two live values and their
// validity share one atomic word; integrated value and window count share
// another. They are intentionally asynchronous, not one simultaneous frame.
static_assert(sizeof(float)==sizeof(std::uint32_t));
static_assert(std::numeric_limits<float>::is_iec559);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
constexpr std::uint32_t invalidMeterBits=0x7fc00000u;
inline std::uint32_t meterBits(float value,bool valid) noexcept {
    return valid&&std::isfinite(value)?std::bit_cast<std::uint32_t>(value):invalidMeterBits;
}
inline float meterValue(std::uint32_t bits) noexcept {
    return bits==invalidMeterBits?floorDb:std::bit_cast<float>(bits);
}
struct LiveMeterReading {
    float momentary=floorDb,shortTerm=floorDb;
    bool momentaryValid=false,shortValid=false;
};
class LiveMeterPublication {
public:
    void reset() noexcept {publish({});}
    void publish(const WindowReading& r) noexcept {
        const auto a=meterBits(r.momentary,r.momentaryValid);
        const auto b=meterBits(r.shortTerm,r.shortValid);
        word_.store((static_cast<std::uint64_t>(a)<<32)|b,std::memory_order_release);
    }
    LiveMeterReading read() const noexcept {
        const auto w=word_.load(std::memory_order_acquire);
        const auto a=static_cast<std::uint32_t>(w>>32),b=static_cast<std::uint32_t>(w);
        return {meterValue(a),meterValue(b),a!=invalidMeterBits,b!=invalidMeterBits};
    }
private:
    std::atomic<std::uint64_t> word_{(static_cast<std::uint64_t>(invalidMeterBits)<<32)|invalidMeterBits};
};
struct IntegratedMeterReading {
    float lufs=floorDb;
    bool valid=false;
    std::uint32_t windows=0;
};
class IntegratedMeterPublication {
public:
    void reset() noexcept {publish(floorDb,false,0);}
    void publish(float value,bool valid,std::uint32_t windows) noexcept {
        word_.store((static_cast<std::uint64_t>(windows)<<32)|meterBits(value,valid),std::memory_order_release);
    }
    IntegratedMeterReading read() const noexcept {
        const auto w=word_.load(std::memory_order_acquire);
        const auto bits=static_cast<std::uint32_t>(w);
        return {meterValue(bits),bits!=invalidMeterBits,static_cast<std::uint32_t>(w>>32)};
    }
private:
    std::atomic<std::uint64_t> word_{invalidMeterBits};
};

// One completed overlapping 400 ms energy window every 100 ms.
// Producer never waits; overflow permanently invalidates this session.
template<std::size_t Capacity> class EnergyQueue {
    static_assert(Capacity>0&&(Capacity&(Capacity-1))==0);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
public:
    void reset() noexcept {
        read_.store(0);write_.store(0);failed_.store(false);
    }
    void invalidate() noexcept {failed_.store(true,std::memory_order_release);}
    bool failed() const noexcept {return failed_.load(std::memory_order_acquire);}
    bool push(double energy) noexcept {
        if(failed())return false;
        if(!std::isfinite(energy)||energy<0.){invalidate();return false;}
        const auto w=write_.load(std::memory_order_relaxed);
        if(w-read_.load(std::memory_order_acquire)>=Capacity){invalidate();return false;}
        values_[w&(Capacity-1)]=energy;
        write_.store(w+1,std::memory_order_release);
        return true;
    }
    bool pop(double& energy) noexcept {
        const auto r=read_.load(std::memory_order_relaxed);
        if(r==write_.load(std::memory_order_acquire))return false;
        energy=values_[r&(Capacity-1)];
        read_.store(r+1,std::memory_order_release);
        return true;
    }
private:
    std::array<double,Capacity> values_{};
    std::atomic<std::uint64_t> read_{0},write_{0};
    std::atomic<bool> failed_{false};
};
struct IntegratedReading {float lufs=floorDb;bool valid=false;double absoluteMean=0.,relativeGateEnergy=0.;};
inline double absoluteGateEnergy() noexcept {
    return std::pow(10.,(-70.+.691)/10.);
}
class IntegratedHistory {
public:
    // Allocate only during quiescent preparation. Count ALL completed windows
    // against the session capacity, including those below the absolute gate.
    void prepare(std::size_t capacity){
        history_.resize(capacity);
        count_=admitted_=0;sum_=0.;failed_=false;
    }
    bool append(double energy) noexcept {
        if(failed_||count_>=history_.size()||!std::isfinite(energy)||energy<0.){
            failed_=true;return false;
        }
        ++count_;
        if(energy>absoluteGateEnergy()){
            history_[admitted_++]=energy;
            sum_+=energy;
        }
        return true;
    }
    std::size_t count() const noexcept {return count_;}
    bool failed() const noexcept {return failed_;}
    IntegratedReading reading() const noexcept {
        if(failed_||admitted_==0)return {};
        const double mean=sum_/static_cast<double>(admitted_);
        const double gate=std::max(absoluteGateEnergy(),mean*.1);
        double sum=0.;std::size_t n=0;
        for(std::size_t i=0;i<admitted_;++i)
            if(history_[i]>gate){sum+=history_[i];++n;}
        if(!n||!std::isfinite(sum))return {};
        return {toLufs(sum/static_cast<double>(n)),true,mean,gate};
    }
private:
    std::vector<double> history_;
    std::size_t count_=0,admitted_=0;
    double sum_=0.;
    bool failed_=false;
};
}
