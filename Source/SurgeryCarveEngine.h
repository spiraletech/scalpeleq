#pragma once
// SURGERY EQ v1.0 / original Spiral Ether Tech surgical CARVE DSP.
// Real-time-safe: fixed storage, no allocations, no host calls in process().
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include "ScalpelBandGain.h"
#include "ExcaliburCarveFilter.h"

namespace surgery {
constexpr int kBandTerritories=7, kSlots=4, kCarves=kBandTerritories*kSlots;
constexpr int kEngineSlots=12;
inline float defaultCarveHz(int bandOrdinal,int slot) noexcept {
    static constexpr double low[]{20,60,120,250,500,2000,6000};
    static constexpr double high[]{60,120,250,500,2000,6000,20000};
    bandOrdinal=std::clamp(bandOrdinal,0,6);slot=std::clamp(slot,0,3);
    return (float)std::exp(std::log(low[bandOrdinal])+
        (slot+1.0)/5.0*std::log(high[bandOrdinal]/low[bandOrdinal]));
}
enum class Channel : int { stereo=0, mid=1, side=2 };
struct CarveConfig {
    double hz=1000.0, depthDb=0.0, q=2.0, thresholdDb=-24.0;
    Channel channel=Channel::stereo;
    bool enabled=false, dynamic=false;
    double gainDb=0.0; // Signed EQ; legacy depth stays positive for old automation.
    bool independentChannel=false; // OMNIS records carry explicit processing domains.
    int steepness=0;
    int filterType=0;
};
class Biquad final {
public:
    void notch(double sr,double frequency,double q,double gainDb) noexcept {
        const double hz=std::clamp(frequency,20.0,sr*0.45);
        const double w=2.0*std::numbers::pi*hz/sr;
        const scalpel::bands::GainResponse response({hz,std::cos(w),std::sin(w)/(2.0*q)},gainDb);
        b0_=response.b0;b1_=response.b1;b2_=response.b2;a1_=response.a1;a2_=response.a2;
    }
    void bandpass(double sr,double frequency,double q) noexcept {
        const double w=2.0*std::numbers::pi*std::clamp(frequency,20.0,sr*0.45)/sr;
        const double alpha=std::sin(w)/(2.0*q),c=std::cos(w),d=1.0/(1.0+alpha);
        b0_=alpha*d;b1_=0.0;b2_=-b0_;a1_=-2.0*c*d;a2_=(1.0-alpha)*d;
    }
    double sample(double x) noexcept {
        const double y=b0_*x+z1_;
        z1_=b1_*x-a1_*y+z2_;
        z2_=b2_*x-a2_*y;
        return y;
    }
    void reset() noexcept {z1_=z2_=0.0;}
private:
    double b0_=1.0,b1_=0,b2_=0,a1_=0,a2_=0,z1_=0,z2_=0;
};
class CarveEngine final {
public:
    // Fixed-lane specialization is opt-in; legacy routing can still switch
    // channels and must keep both detector and filter states warm.
    void setMatrixOptimization(bool sparse,bool fixedMonoLane,int slots=kEngineSlots,
                               excalibur::precision::BellDesignCache* cache=nullptr) noexcept {
        sparse_=sparse;fixedMonoLane_=fixedMonoLane;designCache_=sparse?cache:nullptr;
        matrixSlots_=sparse?std::clamp(slots,1,kEngineSlots):kEngineSlots;
    }
    void prepare(double sr) noexcept {
        sr_=std::max(8000.0,sr);
        attack_=std::exp(-1.0/(0.003*sr_));
        release_=std::exp(-1.0/(0.065*sr_));
        blendAlpha_=std::exp(-1.0/(0.004*sr_));
        coefficientAlpha_=1.0-std::exp(-32.0/(0.008*sr_));
        runningCounts_.fill(0);anyRunning_=false;
        for(auto& n:nodes_){
            n.env=0.0;n.mix=0.0;n.countdown=0;n.detectorHz=-1.;n.detectorQ=-1.;
            n.hz=n.config.hz;n.q=n.config.q;n.depth=gain(n.config);
            for(auto& f:n.eq)f.reset();
            for(auto& f:n.detector)f.reset();
            const auto index=(int)(&n-nodes_.data());
            update(n,index/kEngineSlots*kSlots+index%kEngineSlots);
        }
    }
    void bounds(int bandOrdinal,double a,double b) noexcept {
        if(bandOrdinal<0||bandOrdinal>=kBandTerritories)return;
        low_[(size_t)bandOrdinal]=std::clamp(std::min(a,b),20.0,20000.0);
        high_[(size_t)bandOrdinal]=std::clamp(std::max(a,b),20.0,20000.0);
    }
    void bandTerritoryEnabled(int bandOrdinal,bool enabled) noexcept {
        if(bandOrdinal>=0&&bandOrdinal<kBandTerritories)enabled_[(size_t)bandOrdinal]=enabled;
    }
    void bandTerritoryDomain(int bandOrdinal,Channel domain) noexcept {
        if(bandOrdinal>=0&&bandOrdinal<kBandTerritories)domain_[(size_t)bandOrdinal]=domain;
    }
    void configure(int bandOrdinal,int slot,CarveConfig c) noexcept {
        if(bandOrdinal<0||bandOrdinal>=kBandTerritories||slot<0||slot>=kEngineSlots)return;
        const double requestedHz=c.hz;
        c.hz=std::clamp(c.hz,20.0,std::min(20000.0,sr_*0.45));
        const double lower=std::clamp(low_[(size_t)bandOrdinal],20.0,std::min(20000.0,sr_*0.45));
        const double upper=std::clamp(high_[(size_t)bandOrdinal],lower,std::min(20000.0,sr_*0.45));
        if(c.independentChannel){
            // Parking never rewrites the APVTS frequency. Keep the previous
            // filter center while fading an out-of-territory record to dry.
            if(requestedHz<lower||requestedHz>upper){c.enabled=false;c.hz=nodes_[(size_t)(bandOrdinal*kEngineSlots+slot)].config.hz;}
        }else c.hz=std::clamp(c.hz,lower,upper);
        c.depthDb=std::clamp(c.depthDb,0.0,36.0);
        c.gainDb=std::clamp(c.gainDb,-40.0,40.0);
        c.q=std::clamp(c.q,0.3,96.0);
        c.thresholdDb=std::clamp(c.thresholdDb,-60.0,0.0);
        auto& n=nodes_[(size_t)(bandOrdinal*kEngineSlots+slot)];
        const bool changed=n.config.hz!=c.hz||n.config.q!=c.q||n.config.depthDb!=c.depthDb||n.config.gainDb!=c.gainDb||n.config.steepness!=c.steepness||n.config.filterType!=c.filterType;
        if(sparse_&&(n.config.thresholdDb!=c.thresholdDb||n.dynamicLower<0.)){
            // Conservative margins preserve the exact clamped endpoints;
            // inside the transition use the original logarithmic law.
            n.dynamicLower=std::pow(10.,c.thresholdDb/20.)*(1.-1.e-12);
            n.dynamicUpper=std::pow(10.,(c.thresholdDb+12.)/20.)*(1.+1.e-12);
        }
        n.config=c;
        if(changed)n.countdown=0;
    }
    CarveConfig get(int bandOrdinal,int slot) const noexcept {
        return nodes_[(size_t)(std::clamp(bandOrdinal,0,kBandTerritories-1)*kEngineSlots+std::clamp(slot,0,kEngineSlots-1))].config;
    }
    static double boundaryWeight(double hz,double low,double high) noexcept {
        // Full influence within interval; smooth tails extend up to one-third octave.
        const double spread=std::log(2.0)/3.0;
        const double x=std::log(std::max(20.0,hz));
        const double l=std::log(std::max(20.0,low)),h=std::log(std::max(low,high));
        const auto smooth=[](double v){v=std::clamp(v,0.0,1.0);return v*v*(3.0-2.0*v);};
        return smooth((x-l+spread)/spread)*smooth((h+spread-x)/spread);
    }
    void beginBlock(int soloBandTerritory=-1) noexcept {
        beginBandSoloBlock(soloBandTerritory>=0&&soloBandTerritory<kBandTerritories?1u<<soloBandTerritory:0u);
    }
    void beginBandSoloBlock(unsigned mask) noexcept {
        anyRunning_=false;
        for(int bandOrdinal=0;bandOrdinal<kBandTerritories;++bandOrdinal){
            auto& count=runningCounts_[(size_t)bandOrdinal];count=0;
            auto& indices=runningIndices_[(size_t)bandOrdinal];
            const bool bandTerritoryActive=enabled_[(size_t)bandOrdinal]&&(mask==0||(mask&(1u<<bandOrdinal)));
            for(int slot=0;slot<matrixSlots_;++slot){
                auto& n=nodes_[(size_t)(bandOrdinal*kEngineSlots+slot)];
                const auto& c=n.config;
                const bool active=bandTerritoryActive&&c.enabled&&(!excalibur::precision::usesGain(c.filterType)||std::abs(gain(c))>=0.001);
                n.running=active||n.mix>=1e-8;
                if(n.running){indices[(size_t)count++]=slot;anyRunning_=true;}
                n.weight=active?boundaryWeight(c.hz,low_[(size_t)bandOrdinal],high_[(size_t)bandOrdinal]):0.0;
                if(!n.running&&n.mix>0.0){
                    n.mix=0.0;n.env=0.0;
                    for(auto& f:n.eq)f.reset();
                    for(auto& f:n.detector)f.reset();
                }
            }
        }
    }
    bool hasRunningNodes() const noexcept {return anyRunning_;}
    void processBandTerritorySample(int bandOrdinal,double& mid,double& side) noexcept {
        const int count=sparse_?runningCounts_[(size_t)bandOrdinal]:kEngineSlots;
        const auto& indices=runningIndices_[(size_t)bandOrdinal];
        for(int index=0;index<count;++index){
            const int slot=sparse_?indices[(size_t)index]:index;
            auto& n=nodes_[(size_t)(bandOrdinal*kEngineSlots+slot)];
            if(!n.running) continue;
            const auto& c=n.config;
            if(n.countdown--<=0){
                n.hz+=coefficientAlpha_*(c.hz-n.hz);
                n.q+=coefficientAlpha_*(c.q-n.q);
                n.depth+=coefficientAlpha_*(gain(c)-n.depth);
                update(n,bandOrdinal*kSlots+slot);n.countdown=31;
            }
            const Channel channel=c.independentChannel||domain_[(size_t)bandOrdinal]==Channel::stereo?c.channel:domain_[(size_t)bandOrdinal];
            const double dl=channel==Channel::mid?mid:channel==Channel::side?side:mid+side;
            const double dr=channel==Channel::stereo?mid-side:dl;
            double target=n.weight;
            const bool singleLane=fixedMonoLane_&&channel!=Channel::stereo;
            if(c.dynamic){
                const double detectedL=std::abs(n.detector[0].sample(dl));
                const double detected=singleLane?detectedL:std::max(detectedL,std::abs(n.detector[1].sample(dr)));
                const double a=detected>n.env?attack_:release_;
                n.env=a*n.env+(1.0-a)*detected;
                if(sparse_&&n.dynamicLower>=0.&&n.env<=n.dynamicLower)target=0.;
                else if(!sparse_||n.dynamicLower<0.||n.env<n.dynamicUpper){
                    const double db=20.0*std::log10(std::max(1e-12,n.env));
                    target*=std::clamp((db-c.thresholdDb)/12.0,0.0,1.0);
                }
            }
            n.mix=blendAlpha_*n.mix+(1.0-blendAlpha_)*target;
            const double yl=dl+n.mix*(n.eq[0].sample(dl)-dl);
            const double yr=singleLane?yl:dr+n.mix*(n.eq[1].sample(dr)-dr);
            if(channel==Channel::mid)mid=yl;
            else if(channel==Channel::side)side=yl;
            else{
                mid=(yl+yr)*0.5;side=(yl-yr)*0.5;
            }
        }
    }
    void process(float* left,float* right,std::size_t samples,int soloBandTerritory=-1) noexcept {
        processBandSoloMask(left,right,samples,soloBandTerritory>=0&&soloBandTerritory<kBandTerritories?1u<<soloBandTerritory:0u);
    }
    void processBandSoloMask(float* left,float* right,std::size_t samples,unsigned mask) noexcept {
        if(!left||!right)return;
        beginBandSoloBlock(mask);
        for(std::size_t i=0;i<samples;++i){
            double mid=((double)left[i]+right[i])*0.5,side=((double)left[i]-right[i])*0.5;
            for(int bandOrdinal=0;bandOrdinal<kBandTerritories;++bandOrdinal)processBandTerritorySample(bandOrdinal,mid,side);
            left[i]=(float)(mid+side);right[i]=(float)(mid-side);
        }
    }
private:
    struct Node {
        CarveConfig config{};
        std::array<excalibur::precision::LiveBell,2> eq;
        std::array<Biquad,2> detector;
        double env=0,mix=0,hz=1000,q=2,depth=0,weight=0;
        double detectorHz=-1.,detectorQ=-1.;
        double dynamicLower=-1.,dynamicUpper=-1.;
        bool running=false;
        int countdown=0;
    };
    static double gain(const CarveConfig& config) noexcept {
        return config.gainDb!=0.0?config.gainDb:-config.depthDb;
    }
    void update(Node& n,int cacheSlot) noexcept {
        const int lanes=fixedMonoLane_?1:2;
        for(int lane=0;lane<lanes;++lane)n.eq[(size_t)lane].configure(sr_,std::clamp(n.hz,20.,std::min(20000.,sr_*.45)),
            std::clamp(n.q,.3,96.),std::clamp(n.depth,-40.,40.),std::clamp(n.config.steepness,0,3),std::clamp(n.config.filterType,0,9),
            designCache_,cacheSlot);
        // Coefficients depend only on sample rate, frequency and Q.
        // prepare invalidates this cache; state reset does not change coefficients.
        if(!sparse_||n.hz!=n.detectorHz||n.q!=n.detectorQ){
            for(int lane=0;lane<lanes;++lane)n.detector[(size_t)lane].bandpass(sr_,n.hz,n.q);
            n.detectorHz=n.hz;n.detectorQ=n.q;
        }
    }
    std::array<Node,kBandTerritories*kEngineSlots> nodes_{};
    std::array<std::array<int,kEngineSlots>,kBandTerritories> runningIndices_{};
    std::array<int,kBandTerritories> runningCounts_{};
    bool sparse_=false,fixedMonoLane_=false,anyRunning_=false;
    excalibur::precision::BellDesignCache* designCache_=nullptr;
    int matrixSlots_=kEngineSlots;
    std::array<double,kBandTerritories> low_{20,60,120,250,500,2000,6000};
    std::array<double,kBandTerritories> high_{60,120,250,500,2000,6000,20000};
    std::array<bool,kBandTerritories> enabled_{true,true,true,true,true,true,true};
    std::array<Channel,kBandTerritories> domain_{};
    double sr_=48000,attack_=0.99,release_=0.999,blendAlpha_=0.99,coefficientAlpha_=0.08;
};
} // namespace surgery
