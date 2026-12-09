#pragma once
#include "ExcaliburPolyMatrix.h"

namespace excalibur::poly {
// Settled, linear, full-depth EQ target, before shared suppression and
// audition. Not a measured FFT, nor a compressor/DECAY/LIMIT prediction.
// RootsAudioEngine adds the local shape deltas to the telescoping signed
// bell chain, then applies territory gain and the legacy depth chain.
struct VisionCarve {
    bool active=false;
    int type=0;
    double weight=0.;
    bool legacyDepth=false;
    precision::Bell filter{};
    precision::Complex transfer(precision::Complex z) const noexcept {
        return active?1.+weight*(precision::transfer(filter,z)-1.):precision::Complex(1.);
    }
};
struct VisionBand {
    double low=20.,high=20000.;
    bool hasGain=false,hasLocal=false;
    scalpel::bands::TerritoryGainResponse gain{};
    std::array<VisionCarve,4> carves{};
    void configure(double sr,double lo,double hi,bool enabled,double db) noexcept {
        low=lo;high=hi;hasGain=enabled&&db!=0.;hasLocal=false;
        gain=scalpel::bands::TerritoryGainResponse(sr,lo,hi,hasGain?db:0.);
        carves={};
    }
    void configureCarve(double sr,int slot,surgery::CarveConfig c,bool enabled) noexcept {
        if(slot<0||slot>=4)return;
        auto& v=carves[(size_t)slot];v={};
        const double db=c.gainDb!=0.?c.gainDb:-c.depthDb;
        if(!enabled||!c.enabled||routing::parked(c.hz,low,high,sr)||
           (precision::usesGain(c.filterType)&&std::abs(db)<.001))return;
        if(!precision::designType(sr,c.hz,c.q,db,c.steepness,c.filterType,v.filter))return;
        v.active=true;v.type=c.filterType;v.legacyDepth=c.filterType==0&&c.gainDb==0.;
        v.weight=surgery::CarveEngine::boundaryWeight(c.hz,low,high);
        hasLocal|=v.type!=0;
    }
};
struct VisionStage {
    std::array<VisionBand,7> bands{};
    precision::Complex transfer(double sr,precision::Complex z) const noexcept {
        precision::Complex signedChain=1.,depthChain=1.,gainChain=1.,localDelta=0.;
        for(const auto& b:bands){
            precision::Complex localChain=1.;
            for(const auto& c:b.carves)if(c.active){
                const auto h=c.transfer(z);
                if(c.type!=0)localChain*=h;
                else if(c.legacyDepth)depthChain*=h;
                else signedChain*=h;
            }
            if(b.hasLocal)localDelta+=precision::territoryTransfer(sr,b.low,b.high,z)*(localChain-1.);
            if(b.hasGain)gainChain*=b.gain.transfer(z);
        }
        return (signedChain+localDelta)*gainChain*depthChain;
    }
};
struct Vision {
    std::array<VisionStage,4> stages{};
    std::array<precision::Complex,2> transfer(double sr,precision::Complex z) const noexcept {
        const auto shared=stages[0].transfer(sr,z)*stages[3].transfer(sr,z);
        return {shared*stages[1].transfer(sr,z),shared*stages[2].transfer(sr,z)};
    }
    static double db(precision::Complex h) noexcept {
        return 20.*std::log10(std::max(1.e-12,std::abs(h)));
    }
};
}
