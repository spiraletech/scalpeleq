#pragma once
#include "RootsAudioEngine.h"
#include "ExcaliburCarveRouting.h"

namespace excalibur::poly {
using prism::bands::v2::Config;
using prism::bands::v2::Domain;
using prism::bands::v2::Engine;
using prism::bands::v2::Meter;
using prism::bands::v2::TrackDeltaSource;

// Four serial, independent fixed-storage stages. Logical MASTER is a full
// stereo stage, not an extra physical channel. Shared output suppression
// is applied only by the last stage. No host calls in the realtime path.
class Matrix final {
    struct Stage {
        // Engine has an explicit sample-rate constructor, so initialize it
        // directly instead of relying on aggregate copy-list initialization.
        Stage() noexcept : bands(48000.0) {}
        Engine bands;
        surgery::CarveEngine signedBell, localShape, legacyDepth;
    };
    scalpel::bands::TerritoryGainCache territoryCache_{};
    excalibur::precision::BellDesignCache carveCache_{};
    std::array<Stage,4> stages_{};
    std::array<Domain,7> suppressionDomains_{};
public:
    static constexpr bool validDomain(int d) noexcept {return d>=0&&d<4;}
    static constexpr Domain physical(int d) noexcept {
        return d==1?Domain::mid:d==2?Domain::side:Domain::stereo;
    }
    // A shared stereo detector must stay warm for the surviving lane.
    // Final suppression removes the muted component after all four stages.
    static constexpr bool decayAudible(int d,bool muted,Domain suppression) noexcept {
        return !muted || (suppression!=Domain::stereo && physical(d)!=suppression);
    }
    void prepare(double rate,bool optimize=true) noexcept {
        territoryCache_.reset();carveCache_.reset();
        for(int d=0;d<4;++d){
            auto& s=stages_[(size_t)d];
            const bool fixedMono=d==1||d==2;
            s.bands.setMatrixOptimization(optimize,fixedMono,d==3,optimize?&territoryCache_:nullptr);
            for(auto* e:{&s.signedBell,&s.localShape,&s.legacyDepth})
                e->setMatrixOptimization(optimize,optimize&&fixedMono,surgery::kSlots,optimize?&carveCache_:nullptr);
            s.bands.prepare(rate);
            s.bands.setSpace(50.0);s.bands.setMono(false);
            s.signedBell.prepare(rate);s.localShape.prepare(rate);s.legacyDepth.prepare(rate);
        }
    }
    void configureBand(int d,int band,double low,double high,Config c,
                       double gain,double q,bool mono=false,Domain suppression=Domain::stereo,
                       bool independentMono=false) noexcept {
        if(!validDomain(d)||band<0||band>=7)return;
        auto& s=stages_[(size_t)d];
        c.domain=physical(d);c.solo=false;c.space=50.;
        // Do not suppress or audition the intermediate stages.
        c.muted=d==3&&c.muted;
        s.bands.setBandTerritoryGain(band,gain);s.bands.setBandTerritoryQ(band,q);
        s.bands.setBandTerritoryMono(band,independentMono?(mono&&d!=1):
                                     (d==3&&mono&&suppression!=Domain::mid));
        c.hz=low;s.bands.config(band*2,c);c.hz=high;s.bands.config(band*2+1,c);
        for(auto* e:{&s.signedBell,&s.localShape,&s.legacyDepth}){
            e->bounds(band,low,high);
            e->bandTerritoryEnabled(band,c.present&&c.enabled);
            e->bandTerritoryDomain(band,static_cast<surgery::Channel>(physical(d)));
        }
        if(d==3)suppressionDomains_[(size_t)band]=suppression;
    }
    void configureCarve(int d,int band,int slot,surgery::CarveConfig c) noexcept {
        if(!validDomain(d)||band<0||band>=7||slot<0||slot>=4)return;
        auto& s=stages_[(size_t)d];
        c.channel=static_cast<surgery::Channel>(physical(d));c.independentChannel=true;
        auto local=c;local.enabled=c.enabled&&c.filterType!=0;
        s.localShape.configure(band,slot,local);
        auto depth=c;depth.enabled=c.enabled&&c.filterType==0&&c.gainDb==0.;
        s.legacyDepth.configure(band,slot,depth);
        auto signedBell=c;signedBell.enabled=c.enabled&&c.filterType==0&&c.gainDb!=0.;
        signedBell.depthDb=0.;s.signedBell.configure(band,slot,signedBell);
    }
    void setSoloMask(unsigned mask) noexcept {
        for(int d=0;d<4;++d)stages_[(size_t)d].bands.setBandSoloMask(d==3?mask:0);
    }
    unsigned soloMask() const noexcept {return stages_[3].bands.bandSoloMask();}
    int soloTransitionSamplesRemaining() const noexcept {return stages_[3].bands.soloTransitionSamplesRemaining();}
    Meter meter(int d) const noexcept {return stages_[(size_t)(validDomain(d)?d:3)].bands.meter();}
    void processStageForDiagnostics(int d,float* l,float* r,size_t n,TrackDeltaSource* sharedDecay=nullptr,
                                    bool domainDecay=false,int meterProjection=0) noexcept {
        if(!validDomain(d))return;
        auto& s=stages_[(size_t)d];
        s.bands.process(l,r,n,&s.signedBell,(d==3||domainDecay)?sharedDecay:nullptr,
                        &s.localShape,&s.legacyDepth,d==3?&suppressionDomains_:nullptr,domainDecay,meterProjection);
    }
    void process(float* l,float* r,size_t n,TrackDeltaSource* sharedDecay=nullptr) noexcept {
        for(int d=0;d<4;++d)processStageForDiagnostics(d,l,r,n,sharedDecay);
    }
};
}
