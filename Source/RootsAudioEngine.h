#pragma once
// PRISM BANDS realtime engine v2: 14 independent overlapping EQ bands, stereo
// phase correction, frequency-band audition and inspired compressor profiles.
// Standalone C++20; no allocation, locks, logging or DAW calls in process().
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include "RootsSpectrumColours.h"
#include "ScalpelBandModel.h"
#include "ScalpelBandGain.h"
#include "ScalpelTerritoryGain.h"
#include "ScalpelDynamics.h"
#include "SurgeryCarveEngine.h"
#include "ExcaliburDynamicsControl.h"
#include "Experimental/ScalpelBandStop.h"

namespace prism::bands::v2 {
constexpr int kTerritories=7,kNodes=14;
enum class Domain:int {stereo=0,mid=1,side=2};
enum class Compressor:int {off=0,optical3=1,optical4=2,tube3=3,fet4=4,dynamics176E=5,dynamicsCE1B=6};
enum class Detector:int {linked=0,dual=1,mid=2,side=3};
struct Config {
    double hz=1000.0,gainDb=0.0,q=1.0,space=50.0,thresholdDb=0.0;
    Domain domain=Domain::stereo;
    Compressor comp=Compressor::off;
    Detector detector=Detector::linked;
    double dynamic=0.0,sparkle=0.0,shine=0.0,smooth=0.0,tape=0.0;
    bool phase=false;
    double limit=0.0;
    bool present=true,enabled=true,solo=false;
    double compOffsetDb=0.0,compRatio=0.0;
    bool muted=false; // independent of processing enable and presence
};
struct DynamicsMeter {double detectorDb=-144.0,reductionDb=0.0,liftDb=0.0,appliedDb=0.0;};
struct Meter {
    double correlation=1.0,midRms=0.0,sideRms=0.0,spaceApplied=1.0,largestGrDb=0.0;
    std::array<double,kTerritories> bandTerritoryPeakDb{};
    std::array<DynamicsMeter,kTerritories> dynamics{};
};

// Experimental TRACK adapter seam. The production processor supplies no
// source until its worker, parameters and lifecycle have been certified.
// A source is audio-thread owned and must be allocation/lock free.
struct TrackDelta {
    double normalMid=0.,normalSide=0.,soloMid=0.,soloSide=0.;
};
struct TrackDeltaSource {
    virtual ~TrackDeltaSource()=default;
    virtual void beginSample() noexcept=0;
    virtual TrackDelta delta(int band, const Config& config, double dryMid, double drySide,
                             double auditionMid, double auditionSide) noexcept=0;
};

class Filter {
public:
    void peak(double sr,const Config& c) noexcept {
        const double f=std::clamp(c.hz,1.0,std::min(20000.0,sr*0.49));
        const double w=2.0*std::numbers::pi*f/sr;
        const double a=std::sin(w)/(2.0*std::clamp(c.q,0.15,24.0));
        const double g=std::pow(10.0,std::clamp(c.gainDb,-60.0,60.0)/40.0);
        const double norm=1.0/(1.0+a/g);
        b0_=(1.0+a*g)*norm; b1_=-2.0*std::cos(w)*norm;
        b2_=(1.0-a*g)*norm; a1_=b1_; a2_=(1.0-a/g)*norm;
    }
    // RBJ constant skirt-gain band pass: peak is Q, so normalization by
    // Q gives unity at center frequency. Spectral audition is frequency-only,
    // NOT blind instrument/source separation.
    void tap(double sr,const Config& c) noexcept {
        const double w=2.0*std::numbers::pi*std::clamp(
                         c.hz,1.0,std::min(20000.0,sr*0.49))/sr;
        const double a=std::sin(w)/(2.0*std::clamp(c.q,0.15,24.0));
        const double norm=1.0/(1.0+a);
        b0_=a*norm;b1_=0.0;b2_=-a*norm;
        a1_=-2.0*std::cos(w)*norm;a2_=(1.0-a)*norm;
    }
    void setGainResponse(const scalpel::bands::GainResponse& h) noexcept {
        b0_=h.b0; b1_=h.b1; b2_=h.b2; a1_=h.a1; a2_=h.a2;
    }
    double sample(double v) noexcept {
        const double out=b0_*v+z1_;
        z1_=b1_*v-a1_*out+z2_;
        z2_=b2_*v-a2_*out;
        return out;
    }
    void setEdge(double sr,double frequency,bool highPass) noexcept {
        const auto c=excalibur::precision::territoryEdge(sr,frequency,highPass);
        b0_=c.b0;b1_=c.b1;b2_=c.b2;a1_=c.a1;a2_=c.a2;
    }
    // A band-stop, not a bypass: when BAND OFF is selected the measured
    // interval is removed from the music. Two cascaded sections provide a
    // deep notch with smooth skirts, and the engine crossfades the result.
    void notch(double sr,double low,double high) noexcept {
        const double f=std::clamp(std::sqrt(std::max(20.0,low)*
            std::max(low+0.01,high)),20.0,std::min(20000.0,sr*0.49));
        const double q=std::clamp(f/std::max(1.0,high-low),0.15,24.0);
        const double w=2.0*std::numbers::pi*f/sr;
        const double co=std::cos(w),a=std::sin(w)/(2.0*q);
        const double norm=1.0/(1.0+a);
        b0_=norm;b1_=-2.0*co*norm;b2_=norm;
        a1_=b1_;a2_=(1.0-a)*norm;
    }
    void reset() noexcept {z1_=z2_=0.0;}
private:
    double b0_=1.0,b1_=0.0,b2_=0.0,a1_=0.0,a2_=0.0,z1_=0.0,z2_=0.0;
};

// First-order all-pass quadrature reference. At the selected band's geometric
// center it is approximately 90 degrees from the direct band signal, allowing
// an analytic L/R phase estimate without a look-ahead buffer or added latency.
class Quadrature {
public:
    void set(double sr,double frequency) noexcept {
        const double hz=std::clamp(frequency,20.0,std::min(20000.0,sr*0.49));
        const double k=std::tan(std::numbers::pi*hz/sr);
        coefficient_=(k-1.0)/(k+1.0);
    }
    double sample(double input) noexcept {
        const double output=coefficient_*input+state_;
        state_=input-coefficient_*output;
        return output;
    }
    void reset() noexcept {state_=0.0;}
private:
    double coefficient_=0.0,state_=0.0;
};

class Engine {
public:
    explicit Engine(double sampleRate=48000.0) noexcept { prepare(sampleRate); }
    static constexpr auto defaults=scalpel::bands::Model::factoryBoundaries;
    void prepare(double sampleRate) noexcept {
        sr_=std::max(8000.0,sampleRate);
        correlationAlpha_=std::exp(-1.0/(0.025*sr_));
        sideAlpha_=std::exp(-1.0/(0.008*sr_));
        gainSmoothingAlpha_=std::exp(-1.0/(0.010*sr_));
        phaseAnalysisAlpha_=std::exp(-1.0/(0.060*sr_));
        denseRelease_=std::exp(-1.0/(0.50*sr_));
        fastProfileSustainRelease_=std::exp(-1.0/(0.155*sr_));
        releaseMemoryAttack_=std::exp(-1.0/(0.080*sr_));
        releaseMemoryDecay_=std::exp(-1.0/(0.400*sr_));
        bandGainAlpha_=std::exp(-32.0/(0.010*sr_));
        optoAttackAlpha_=std::exp(-1.0/(0.010*sr_));
        optoReleaseAlpha_=std::exp(-1.0/(0.350*sr_));
        optoReleaseDeepAlpha_=std::exp(-1.0/(1.000*sr_));
        globalMidPower_=globalSidePower_=0.0;appliedSpace_=1.0;
        grMax_=0.0;meter_={};
        previousBandSoloMask_=0;bandSoloMix_.fill(0.0);normalSoloMix_=1.0;soloFadeLeft_=0;
        gainCountdown_=0;
        for(int i=0;i<kNodes;++i) {
            auto& node=nodes_[(size_t)i];
            if(!haveConfig_) {node.config.hz=defaults[(size_t)i];}
            node.midEq.reset();node.sideEq.reset();
            node.midTap.reset();node.sideTap.reset();
            node.g1=node.g2=node.releaseMemory=0.0;
            node.detectorDb=-144.0;
            node.e1=node.e2=node.sideEnergy=node.midEnergy=0.0;
            node.optoEnvelope=0.0;node.phaseMix=0.0;node.limitAmount=0.0;node.appliedCompDb=0.0;
            node.phaseLeft.reset();node.phaseRight.reset();
            node.phaseReal=node.phaseImag=node.phaseLeftPower=
                node.phaseRightPower=node.phaseAngle=0.0;
            node.phaseDirectPower=node.phaseQuadraturePower=node.phaseSelfCross=0.0;
            node.muteMidActive=node.muteSideActive=false;
            node.presenceMix=node.config.present?1.0:0.0;
            node.enableMix=node.config.enabled?1.0:0.0;
            node.muteMix=node.config.muted?1.0:0.0;
            node.monoMix=(bandTerritoryMono_[(size_t)(i/2)] && node.config.domain!=Domain::mid)?1.0:0.0;
            node.compMix=node.config.comp==Compressor::off?0.0:1.0;
            node.threshold=node.config.thresholdDb;
            node.compOffset=node.config.compOffsetDb;
            node.ratioSlope=0.75;
            updateFilters(i);
            config(i,node.config);
        }
        haveConfig_=true;
        for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal){
            auto& taps=soloBands_[(size_t)bandOrdinal];
            for(auto& f:taps.filters)f.reset();
            gainBands_[(size_t)bandOrdinal]={};
            for(auto& f:bandTerritoryFxBands_[(size_t)bandOrdinal].filters)f.reset();
            for(auto& f:bandTerritoryMuteBands_[(size_t)bandOrdinal].filters)f={};
            updateSoloBand(bandOrdinal);
        }
    }
    void config(int index, Config c) noexcept {
        if(index<0||index>=kNodes)return;
        // 20 kHz remains addressable at 44.1 kHz while retaining margin
        // below Nyquist for every recursive section.
        c.hz=std::clamp(c.hz,20.0,std::min(20000.0,sr_*0.49));
        c.q=std::clamp(c.q,0.15,24.0);
        c.gainDb=0.0; // historical node gain retired: handles are Hz only
        c.space=std::clamp(c.space,0.0,100.0);
        c.thresholdDb=std::clamp(c.thresholdDb,-60.0,0.0);
        auto& n=nodes_[(size_t)index];
        const bool changed=n.config.hz!=c.hz || n.config.q!=c.q;
        n.config=c;
        const auto previous=n.profile;
        if(c.comp!=Compressor::off)n.profile=c.comp;
        if(!matrixOptimized_||previous!=n.profile||n.timingRate!=sr_){
            n.timingRate=sr_;
            n.attack=std::exp(-1.0/((n.profile==Compressor::fet4?0.0008:n.profile==Compressor::tube3?0.012:n.profile==Compressor::dynamics176E?0.0008:n.profile==Compressor::dynamicsCE1B?0.001:0.010)*sr_));
            n.release=std::exp(-1.0/((n.profile==Compressor::fet4?0.14:n.profile==Compressor::tube3?0.32:n.profile==Compressor::dynamics176E?0.075:n.profile==Compressor::dynamicsCE1B?0.05:0.65)*sr_));
        }
        if(changed){updateFilters(index);updateSoloBand(index/2);}
    }
    Config get(int index) const noexcept {return nodes_[(size_t)std::clamp(index,0,kNodes-1)].config;}
    void setSpace(double value) noexcept {space_=std::clamp(value,0.0,100.0);}
    // Only fixed MATRIX stages opt into skipping unreachable phase analysis
    // and deferring the meter-only logarithm until the end of the block.
    void setMatrixOptimization(bool enabled,bool fixedMono,bool finalStage=true,
                               scalpel::bands::TerritoryGainCache* sharedCache=nullptr) noexcept {
        matrixOptimized_=enabled;fixedMonoStage_=enabled&&fixedMono;
        matrixFinalStage_=finalStage;territoryCache_=enabled?sharedCache:nullptr;
    }
    // Exactly seven parent-band gains. Frequency handles never own gain.
    void setBandTerritoryGain(int bandOrdinal,double gainDb) noexcept {
        if(bandOrdinal>=0&&bandOrdinal<kTerritories)
            bandTerritoryGainDb_[(size_t)bandOrdinal]=std::clamp(gainDb,-60.0,60.0);
    }
    double bandTerritoryGain(int bandOrdinal) const noexcept {
        return bandOrdinal>=0&&bandOrdinal<kTerritories?bandTerritoryGainDb_[(size_t)bandOrdinal]:0.0;
    }
    // Retain legacy host Q for session compatibility. BAND level now owns
    // the complete territory; this value cannot narrow it into a bell.
    // Surgical Q remains independently controlled by each CARVE slot.
    void setBandTerritoryQ(int bandOrdinal,double q) noexcept {
        if(bandOrdinal>=0&&bandOrdinal<kTerritories)bandTerritoryQ_[(size_t)bandOrdinal]=std::clamp(q,0.5,4.0);
    }
    void setMono(bool mono) noexcept {mono_=mono;} // legacy only; UI uses setBandMono()
    void setBandTerritoryMono(int bandOrdinal,bool enabled) noexcept {
        if(bandOrdinal>=0&&bandOrdinal<kTerritories)bandTerritoryMono_[(size_t)bandOrdinal]=enabled;
    }
    static constexpr unsigned allBandsMask=(1u<<kTerritories)-1u;
    void setBandSoloMask(unsigned mask) noexcept {bandSoloMask_=mask&allBandsMask;}
    unsigned bandSoloMask() const noexcept {return bandSoloMask_;}
    // Compatibility for existing standalone single-band DSP callers.
    void setSoloBandTerritory(int band) noexcept {
        setBandSoloMask(band>=0&&band<kTerritories?1u<<band:0u);
    }
    int soloBandTerritory() const noexcept {
        for(int band=0;band<kTerritories;++band)
            if(bandSoloMask_==(1u<<band))return band;
        return -1;
    }
    Meter meter() const noexcept {return meter_;}
    int soloTransitionSamplesRemaining() const noexcept {return soloFadeLeft_;}
    void process(float* l,float* r,std::size_t count,surgery::CarveEngine* carves=nullptr, TrackDeltaSource* track=nullptr,surgery::CarveEngine* localShapes=nullptr,surgery::CarveEngine* legacyCarves=nullptr,
                 const std::array<Domain,kTerritories>* suppressionDomains=nullptr,
                 bool independentMono=false,int meterProjection=0) noexcept {
        if(!l||!r||count==0)return;
        if(carves)carves->beginBlock();
        if(localShapes)localShapes->beginBlock();
        unsigned presentMask=0;
        for(int band=0;band<kTerritories;++band)if(nodes_[(size_t)(band*2)].config.present)presentMask|=1u<<band;
        const unsigned selectedMask=bandSoloMask_&presentMask;
        const unsigned requestedMask=selectedMask==presentMask?0u:selectedMask;
        if(legacyCarves)legacyCarves->beginBandSoloBlock(requestedMask);
        // Block-level bypass only when no enabled node or smoothed tail
        // is running. Legacy and dense reference retain the original scans.
        if(matrixOptimized_){
            if(carves&&!carves->hasRunningNodes())carves=nullptr;
            if(localShapes&&!localShapes->hasRunningNodes())localShapes=nullptr;
            if(legacyCarves&&!legacyCarves->hasRunningNodes())legacyCarves=nullptr;
        }
        // All seven selected is the ordinary processed output, not a sum
        // of seven non-complementary audition filters.
        const bool groupAudition=requestedMask!=0&&requestedMask!=allBandsMask;
        if(requestedMask!=previousBandSoloMask_){
            previousBandSoloMask_=requestedMask;
            soloFadeLeft_=soloFadeTotal_=std::max(1,(int)std::lround(sr_*0.008));
            soloStartNormal_=normalSoloMix_;soloStartBands_=bandSoloMix_;
        }
        // The first three fixed MATRIX stages never audition. Only the
        // final MASTER publishes the post-processing band-peak meter.
        // Retain the full legacy and final-stage audition/measurement path.
        const bool measureAudition=!matrixOptimized_||matrixFinalStage_||
            groupAudition||normalSoloMix_!=1.0||soloFadeLeft_>0;
        // Intermediate stages normally skip suppression. Independent
        // MONO activates only the affected stage, including its fade tail.
        bool suppressTerritories=!matrixOptimized_||matrixFinalStage_;
        if(!suppressTerritories)for(int band=0;band<kTerritories;++band){
            const auto& node=nodes_[(size_t)(band*2)];
            if(bandTerritoryMono_[(size_t)band]||node.monoMix>1.e-8||node.muteSideActive){
                suppressTerritories=true;break;
            }
        }
        double sumL=0.0,sumR=0.0,sumCross=0.0,sumM=0.0,sumS=0.0;
        double greatestGr=0.0;
        std::array<double,kTerritories> blockBandTerritoryPeak{};
        const double globalWidth=mono_?0.0:spaceToWidth(space_);
        for(std::size_t i=0;i<count;++i) {
            if(gainCountdown_--==0){
                updateBandGain();
                gainCountdown_=31;
            }
            const double dryM=((double)l[i]+(double)r[i])*0.5;
            const double dryS=((double)l[i]-(double)r[i])*0.5;
            double m=dryM,s=dryS;
            if(track)track->beginSample();
            double carveMid=dryM,carveSide=dryS;
            // One DSP state per BAND; each pair of handles is ONLY the
            // boundary definition. One stereo/dynamics profile per BAND.
            std::array<double,kTerritories> processedM{},processedS{};
            for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal) {
                auto& node=nodes_[(size_t)(bandOrdinal*2)];
                auto& tap=bandTerritoryFxBands_[(size_t)bandOrdinal].filters;
                // Keep both components measurable for phase-safe SPACE,
                // even if compression was restricted to MID or SIDE.
                // MATRIX MID/SIDE has fixed lane, neutral SPACE, no PHASE,
                // no local audition and no cross-lane suppression. The
                // unprocessed tap contributes exactly zero to the delta.
                const double bandMid=fixedMonoStage_&&node.config.domain==Domain::side?
                    0.:tap[1].sample(tap[0].sample(dryM));
                const double bandSide=fixedMonoStage_&&node.config.domain==Domain::mid?
                    0.:tap[3].sample(tap[2].sample(dryS));
                if(!fixedMonoStage_){
                    const double ea=1.0-correlationAlpha_;
                    node.midEnergy+=ea*(bandMid*bandMid-node.midEnergy);
                    node.sideEnergy+=ea*(bandSide*bandSide-node.sideEnergy);
                }
                const double beforeMid=carveMid,beforeSide=carveSide;
                if(carves)carves->processBandTerritorySample(bandOrdinal,carveMid,carveSide);
                double localMid=bandMid,localSide=bandSide;
                if(localShapes)localShapes->processBandTerritorySample(bandOrdinal,localMid,localSide);
                const double shapedMid=localMid+(carveMid-beforeMid);
                const double shapedSide=localSide+(carveSide-beforeSide);
                double fm=shapedMid,fs=shapedSide;
                applyBandTerritoryEffects(bandOrdinal,shapedMid,shapedSide,fm,fs,greatestGr);
                m+=fm-bandMid;s+=fs-bandSide;
                // Apply the full-mix delta after local dynamics, before
                // territory gain. The SOLO delta uses its own audition tap;
                // never subtract the full dry correction from that tap.
                if(track){
                    const auto d=track->delta(bandOrdinal,node.config,dryM,dryS,fm,fs);
                    const double wet=node.presenceMix*node.enableMix;
                    const double active=wet*(1.0-node.muteMix);
                    const auto muteLane=suppressionDomains?(*suppressionDomains)[(size_t)bandOrdinal]:Domain::stereo;
                    const double midWet=muteLane==Domain::side?wet:active;
                    const double sideWet=muteLane==Domain::mid?wet:active;
                    if(midWet>0.0||sideWet>0.0){
                        if(node.config.domain!=Domain::side){
                            m+=midWet*d.normalMid;fm+=midWet*d.soloMid;
                        }
                        if(node.config.domain!=Domain::mid){
                            s+=sideWet*d.normalSide;fs+=sideWet*d.soloSide;
                        }
                    }
                }
                if(measureAudition){
                auto& gain=gainBands_[(size_t)bandOrdinal];
                if(gain.db!=0.0){
                    if(matrixOptimized_&&!fixedMonoStage_&&node.config.domain==Domain::stereo)
                        gain.auditionPair.sample(fm,fs);
                    else{
                        if(node.config.domain!=Domain::side)fm=gain.filters[2].sample(fm);
                        if(node.config.domain!=Domain::mid)fs=gain.filters[3].sample(fs);
                    }
                }
                processedM[(size_t)bandOrdinal]=fm;processedS[(size_t)bandOrdinal]=fs;
                // Measure the audible local audition contribution, including
                // mute/mono. A held historical peak is not a present overload.
                const double audibleSide=fs*(1.-node.monoMix*node.enableMix);
                // MATRIX MUTE owns the assigned physical lane, not the
                // full stereo audition tap. Retain the legacy meter path.
                const auto muteDomain=suppressionDomains?(*suppressionDomains)[(size_t)bandOrdinal]:Domain::stereo;
                const bool partialMute=suppressionDomains&&muteDomain!=Domain::stereo;
                const double peakMid=partialMute&&muteDomain==Domain::mid?fm*(1.-node.muteMix):fm;
                const double peakSide=partialMute&&muteDomain==Domain::side?audibleSide*(1.-node.muteMix):audibleSide;
                const double bandPeak=(meterProjection==1||node.config.domain==Domain::mid)?std::abs(peakMid):
                    (meterProjection==2||node.config.domain==Domain::side)?std::abs(peakSide):
                    std::max(std::abs(peakMid+peakSide),std::abs(peakMid-peakSide));
                blockBandTerritoryPeak[(size_t)bandOrdinal]=std::max(blockBandTerritoryPeak[(size_t)bandOrdinal],
                    node.presenceMix*(partialMute?1.:(1.-node.muteMix))*bandPeak);
                }
            }
            for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal){
                auto& gain=gainBands_[(size_t)bandOrdinal];
                if(gain.db==0.0)continue;
                const auto domain=nodes_[(size_t)(bandOrdinal*2)].config.domain;
                if(matrixOptimized_&&!fixedMonoStage_&&domain==Domain::stereo)
                    gain.outputPair.sample(m,s);
                else{
                    if(domain!=Domain::side)m=gain.filters[0].sample(m);
                    if(domain!=Domain::mid)s=gain.filters[1].sample(s);
                }
            }
            // Retarget the current mix, not an obsolete previous selection.
            // Existing members stay at unity; adding/removing other members
            // never restarts their level. No allocations or host writes.
            if(soloFadeLeft_>0){
                const double t=(double)(soloFadeTotal_-soloFadeLeft_+1)/soloFadeTotal_;
                const double mix=t*t*(3.0-2.0*t); // zero slope at either endpoint
                normalSoloMix_=soloStartNormal_+((groupAudition?0.0:1.0)-soloStartNormal_)*mix;
                for(int band=0;band<kTerritories;++band){
                    const double target=groupAudition&&(requestedMask&(1u<<band))?1.0:0.0;
                    bandSoloMix_[(size_t)band]=soloStartBands_[(size_t)band]+(target-soloStartBands_[(size_t)band])*mix;
                }
                --soloFadeLeft_;
            }
            if(normalSoloMix_!=1.0){
                m*=normalSoloMix_;s*=normalSoloMix_;
                for(int band=0;band<kTerritories;++band){
                    const auto& node=nodes_[(size_t)(band*2)];
                    const double audible=bandSoloMix_[(size_t)band]*node.presenceMix*(1.0-node.muteMix);
                    // Preserve the untouched lane in MATRIX SOLO exactly
                    // as the final normal-playback suppression stage does.
                    // The legacy path keeps its original audition semantics.
                    const auto muteDomain=suppressionDomains?(*suppressionDomains)[(size_t)band]:Domain::stereo;
                    const double unmuted=bandSoloMix_[(size_t)band]*node.presenceMix;
                    const double audibleMid=muteDomain==Domain::side?unmuted:audible;
                    const double audibleSide=muteDomain==Domain::mid?unmuted:audible;
                    if(audibleMid==0.0&&audibleSide==0.0)continue;
                    if(node.config.domain!=Domain::side)m+=audibleMid*processedM[(size_t)band];
                    if(node.config.domain!=Domain::mid)
                        s+=audibleSide*processedS[(size_t)band]*(1.0-node.monoMix*node.enableMix);
                }
            }
            // Legacy depth CARVEs remain a post-band stage, but no filter is
            // allowed to follow the final territory MUTE and regenerate energy.
            if(legacyCarves)for(int band=0;band<kTerritories;++band)
                legacyCarves->processBandTerritorySample(band,m,s);
            // MUTE removes its territory only in the assigned channel
            // domain. BAND OFF bypasses effects, not audio. MONO uses
            // that same independently filtered territory on SIDE only, so
            // its audible width change extends throughout the actual band
            // boundaries, not just the narrower colour/compressor tap.
            // Continuous notch state + 10 ms wet smoothing prevent clicks.
            if(suppressTerritories)
            for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal){
                auto& node=nodes_[(size_t)(bandOrdinal*2)];
                const double muted=node.presenceMix*node.muteMix;
                const auto suppressionDomain=suppressionDomains?(*suppressionDomains)[(size_t)bandOrdinal]:node.config.domain;
                const double midMuted=suppressionDomain==Domain::side?0.0:muted;
                const double sideMuted=suppressionDomain==Domain::mid?0.0:muted;
                const auto monoDomain=independentMono?node.config.domain:suppressionDomain;
                const double monoWet=monoDomain==Domain::mid?0.0:
                    node.monoMix*node.enableMix*node.presenceMix;
                const double sideWet=1.0-(1.0-sideMuted)*(1.0-monoWet);
                // Skip the high-order filter while fully dry. Reset it once
                // after the smoothed wet envelope reaches zero so stale
                // ringing cannot replay at the next engagement.
                if(midMuted>1.e-8){
                    node.muteMidActive=true;
                    auto& filter=bandTerritoryMuteBands_[(size_t)bandOrdinal].filters[0];
                    m+=midMuted*(filter.sample(m)-m);
                }else if(node.muteMidActive){
                    bandTerritoryMuteBands_[(size_t)bandOrdinal].filters[0].reset();
                    node.muteMidActive=false;
                }
                if(sideWet>1.e-8){
                    node.muteSideActive=true;
                    auto& filter=bandTerritoryMuteBands_[(size_t)bandOrdinal].filters[1];
                    s+=sideWet*(filter.sample(s)-s);
                }else if(node.muteSideActive){
                    bandTerritoryMuteBands_[(size_t)bandOrdinal].filters[1].reset();
                    node.muteSideActive=false;
                }
            }
            globalMidPower_=correlationAlpha_*globalMidPower_+
                            (1.0-correlationAlpha_)*m*m;
            globalSidePower_=correlationAlpha_*globalSidePower_+
                             (1.0-correlationAlpha_)*s*s;
            double allowed=globalWidth;
            if(globalWidth>1.0&&globalSidePower_>1e-15)
                allowed=std::min(globalWidth,
                    std::max(1.0,std::sqrt(0.98*globalMidPower_/globalSidePower_)));
            appliedSpace_=sideAlpha_*appliedSpace_+(1.0-sideAlpha_)*allowed;
            if(mono_ || (globalWidth==0.0 && appliedSpace_<1e-6))
                appliedSpace_=0.0; // finish smoothed collapse at exact mono
            const double outL=m+appliedSpace_*s;
            const double outR=m-appliedSpace_*s;
            l[i]=(float)outL;r[i]=(float)outR;
            sumL+=outL*outL;sumR+=outR*outR;sumCross+=outL*outR;
            sumM+=m*m;sumS+=(appliedSpace_*s)*(appliedSpace_*s);
        }
        meter_.correlation=(sumL>1e-20&&sumR>1e-20)?
           std::clamp(sumCross/std::sqrt(sumL*sumR),-1.0,1.0):1.0;
        meter_.midRms=std::sqrt(sumM/(double)count);
        meter_.sideRms=std::sqrt(sumS/(double)count);
        meter_.spaceApplied=appliedSpace_;
        meter_.largestGrDb=greatestGr;
        for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal){
            auto& node=nodes_[(size_t)(bandOrdinal*2)];
            if(matrixOptimized_&&(node.profile==Compressor::dynamics176E||node.profile==Compressor::dynamicsCE1B))
                node.detectorDb=20.0*std::log10(std::max(1e-12,node.e1));
            if(matrixOptimized_)node.appliedCompDb=excalibur::dynamics::appliedGainDb(node.appliedMeterGain,node.appliedMeterWet);
            meter_.bandTerritoryPeakDb[(size_t)bandOrdinal]=20.0*std::log10(std::max(1.0e-12,blockBandTerritoryPeak[(size_t)bandOrdinal]));
            const double wet=node.compMix*node.presenceMix*node.enableMix;
            meter_.dynamics[(size_t)bandOrdinal]={node.detectorDb,node.g2*wet,node.g1*wet,node.appliedCompDb};
        }
    }
private:
    struct Node {
        Config config{};
        double attack=0.99,release=0.999;
        Filter midEq,sideEq,midTap,sideTap;
        double timingRate=0.;
        Quadrature phaseLeft,phaseRight;
        double g1=0,g2=0,compOffset=0,ratioSlope=0.75,releaseMemory=0.0,detectorDb=-144.0;
        double e1=0.0,e2=0.0,midEnergy=0.0,sideEnergy=0.0;
        double optoEnvelope=0.0,phaseMix=0.0,limitAmount=0.0,appliedCompDb=0.0;
        double appliedMeterGain=1.,appliedMeterWet=0.;
        double phaseReal=0.0,phaseImag=0.0,phaseLeftPower=0.0,
               phaseRightPower=0.0,phaseAngle=0.0;
        double phaseDirectPower=0.0,phaseQuadraturePower=0.0,phaseSelfCross=0.0;
        double presenceMix=1,enableMix=1,muteMix=0,monoMix=0,compMix=0,threshold=0;
        bool muteMidActive=false,muteSideActive=false;
        Compressor profile=Compressor::optical3;
    };
    void applyBandTerritoryEffects(int bandOrdinal, double bandMid, double bandSide,
                          double& m, double& s, double& greatestGr) noexcept {
        auto& node=nodes_[(size_t)(bandOrdinal*2)];
        const auto& c=node.config;
        const double originalM=m,originalS=s;
        const double a=1.0-gainSmoothingAlpha_;
        node.presenceMix+=a*((c.present?1.0:0.0)-node.presenceMix);
        node.enableMix+=a*((c.enabled?1.0:0.0)-node.enableMix);
        node.muteMix+=a*((c.muted?1.0:0.0)-node.muteMix);
        // MID is already mono; its MONO flag must never suppress the untouched SIDE.
        // Keep the stored flag for session recall and smooth the effective routing.
        const bool monoActive=bandTerritoryMono_[(size_t)bandOrdinal]&&c.domain!=Domain::mid;
        node.monoMix+=a*((monoActive?1.0:0.0)-node.monoMix);
        node.compMix+=a*((c.comp==Compressor::off?0.0:1.0)-node.compMix);
        node.threshold+=a*(c.thresholdDb-node.threshold);
        node.compOffset+=a*(std::clamp(c.compOffsetDb,-9.0,9.0)-node.compOffset);
        double correctedMid=bandMid,correctedSide=bandSide;
        if(c.domain!=Domain::mid && std::abs(c.space-50.0)>1e-5){
            const double requested=spaceToWidth(c.space);
            double allowed=requested;
            if(requested>1.0&&node.sideEnergy>1e-15)
                allowed=std::min(requested,std::max(1.0,
                   std::sqrt(0.98*node.midEnergy/node.sideEnergy)));
            // Only the SIDE content in this BAND is changed.
            s+=(allowed-1.0)*bandSide;
        }
        // Analyze the complex L/R cross-power at this band's center. Split
        // the correction between channels to keep the common phase reference.
        // Only stereo bands can rotate L/R without crossing a domain boundary.
        if(!fixedMonoStage_){
        const double bandL=bandMid+bandSide;
        const double bandR=bandMid-bandSide;
        const double quadL=node.phaseLeft.sample(bandL);
        const double quadR=node.phaseRight.sample(bandR);
        const double pe=1.0-phaseAnalysisAlpha_;
        node.phaseReal+=pe*(bandL*bandR+quadL*quadR-node.phaseReal);
        node.phaseImag+=pe*(quadL*bandR-bandL*quadR-node.phaseImag);
        node.phaseLeftPower+=pe*(bandL*bandL+quadL*quadL-node.phaseLeftPower);
        node.phaseRightPower+=pe*(bandR*bandR+quadR*quadR-node.phaseRightPower);
        // A first-order allpass is exactly quadrature only at its design
        // center. Estimate its common in-phase component from measured
        // self-power, then orthogonalize the rotation for coherent signals.
        // Bounded denominator prevents gain explosions on narrow/quiet data.
        node.phaseDirectPower+=pe*(bandL*bandL+bandR*bandR-node.phaseDirectPower);
        node.phaseQuadraturePower+=pe*(quadL*quadL+quadR*quadR-node.phaseQuadraturePower);
        node.phaseSelfCross+=pe*(bandL*quadL+bandR*quadR-node.phaseSelfCross);
        if(c.domain==Domain::stereo && (c.phase || node.phaseMix>1.0e-8)){
            const double phaseNorm=std::sqrt(std::max(0.0,node.phaseLeftPower*node.phaseRightPower));
            const double power=std::max(1.0e-16,node.phaseDirectPower);
            const double self=std::clamp(node.phaseSelfCross/power,-.95,.95);
            const double spread=std::sqrt(std::max(0.0,node.phaseQuadraturePower/power-self*self));
            const double normalizer=std::max(.40,spread);
            const double correctedImag=node.phaseImag/normalizer;
            const double coherence=phaseNorm>1.0e-16?
                std::hypot(node.phaseReal,correctedImag)/phaseNorm:0.0;
            const double balance=std::min(node.phaseLeftPower,node.phaseRightPower)/
                std::max(1e-16,std::max(node.phaseLeftPower,node.phaseRightPower));
            const double confidence=std::clamp((coherence-0.65)/0.25,0.0,1.0)
                *std::clamp((balance-0.01)/0.04,0.0,1.0)
                *std::clamp(phaseNorm/1e-8,0.0,1.0)
                *std::clamp((spread-.30)/.20,0.0,1.0);
            if(confidence>0.0){
                const double angle=std::atan2(correctedImag,node.phaseReal);
                node.phaseAngle+=pe*std::remainder(angle-node.phaseAngle,2.0*std::numbers::pi);
            }
            node.phaseMix+=a*((c.phase?confidence:0.0)-node.phaseMix);
            const double cosine=std::cos(0.5*node.phaseAngle);
            const double sine=std::sin(0.5*node.phaseAngle);
            const double orthogonalL=(quadL-self*bandL)/normalizer;
            const double orthogonalR=(quadR-self*bandR)/normalizer;
            const double left=bandL*cosine+orthogonalL*sine;
            const double right=bandR*cosine-orthogonalR*sine;
            correctedMid+=node.phaseMix*(0.5*(left+right)-bandMid);
            correctedSide+=node.phaseMix*(0.5*(left-right)-bandSide);
            m+=correctedMid-bandMid;
            s+=correctedSide-bandSide;
        }else{
            node.phaseMix=0.0;
            node.phaseAngle=0.0;
        }
        } // fixed MID/SIDE stages cannot enter phase rotation
        const double tapM=c.domain==Domain::side?0.0:correctedMid;
        const double tapS=c.domain==Domain::mid?0.0:correctedSide;
        // Track each domain's compressor gain for multiplicative LIMIT composition.
        // The optical detector intentionally retains its existing pre-compressor tap.
        double compressorMidGain=1.0,compressorSideGain=1.0;
        if(node.profile==Compressor::dynamics176E||node.profile==Compressor::dynamicsCE1B){
            const bool dense=node.profile==Compressor::dynamicsCE1B;
            const double level=c.domain==Domain::mid?std::abs(tapM):
                c.domain==Domain::side?std::abs(tapS):
                std::max(std::abs(tapM+tapS),std::abs(tapM-tapS));
            node.e1=follow(node.e1,level,node.attack,node.release);
            // At nonpositive trim both profiles have full lift and zero
            // reduction between -62 and -40 dB. Use interior bounds only.
            // Keep the actual detector reading for the block-end meter.
            const bool plateau=matrixOptimized_&&node.compOffset>=-9.&&node.compOffset<=0.&&node.e1>=.0008&&node.e1<=.0099;
            if(!plateau)node.detectorDb=20.0*std::log10(std::max(1e-12,node.e1));
            const double ratio=c.compRatio>=1.0?c.compRatio:(dense?6.0:4.0);
            node.ratioSlope+=a*((1.0-1.0/ratio)-node.ratioSlope);
            const auto target=plateau?
                scalpel::dynamics::Gain{0.,(dense?6.:3.)*(1.+node.compOffset/9.)}:
                scalpel::dynamics::transfer(node.detectorDb,node.compOffset,node.ratioSlope,dense);
            // Key release memory from the incoming level, before the slower
            // peak envelope. A short hit cannot charge it during the tail.
            constexpr double referenceAmplitude=0.125892541179; // -18 dBFS
            const double activity=std::clamp((level/referenceAmplitude-1.0)*2.0,0.0,1.0);
            node.releaseMemory=follow(node.releaseMemory,activity,releaseMemoryAttack_,releaseMemoryDecay_);
            const double release=std::lerp(node.release,
                dense?denseRelease_:fastProfileSustainRelease_,node.releaseMemory);
            node.g2=follow(node.g2,target.reductionDb,node.attack,release);
            node.g1=follow(node.g1,target.liftDb,gainSmoothingAlpha_,gainSmoothingAlpha_);
            const double gainDb=node.g1-node.g2;
            const double delta=node.compMix*(matrixOptimized_&&gainDb==0.?0.:std::pow(10.0,gainDb/20.0)-1.0);
            compressorMidGain=compressorSideGain=1.0+delta;
            m+=delta*tapM;s+=delta*tapS;
            greatestGr=std::max(greatestGr,node.g2*node.compMix*node.enableMix*node.presenceMix);
        }else{
            const double ratio=node.profile==Compressor::optical4 ||
                      node.profile==Compressor::fet4?4.0:3.0;
            const double stereoPeak=std::max(std::abs(tapM+tapS),
                              std::abs(tapM-tapS));
            const double level1=c.detector==Detector::mid?std::abs(tapM):
                  c.detector==Detector::side?std::abs(tapS):
                  c.detector==Detector::linked?stereoPeak:std::abs(tapM);
            const double level2=c.detector==Detector::dual?std::abs(tapS):level1;
            node.e1=follow(node.e1,level1,node.attack,node.release);
            node.e2=follow(node.e2,level2,node.attack,node.release);
            if(node.compMix>1e-8) {
            const double g1=compressGain(node.e1,node.threshold,ratio,node.profile);
            const double g2=compressGain(node.e2,node.threshold,ratio,node.profile);
            const double mg=c.detector==Detector::side?1.0:g1;
            const double sg=c.detector==Detector::mid?1.0:
                  c.detector==Detector::dual?g2:g1;
            greatestGr=std::max(greatestGr,-20.0*std::log10(
                std::max(1e-9,std::min(mg,sg)))*node.compMix*
                node.enableMix*node.presenceMix);
            compressorMidGain=1.0+node.compMix*(mg-1.0);
            compressorSideGain=1.0+node.compMix*(sg-1.0);
            m+=node.compMix*tapM*(mg-1.0);
            s+=node.compMix*tapS*(sg-1.0);
            }
        }
        // Exact scalar of the applied parallel compressor tap, not total
        // mix gain. Modern profiles link both lanes; legacy dual detectors
        // do not have a unique scalar, so report only the modern profiles.
        const bool modernComp=node.profile==Compressor::dynamics176E||node.profile==Compressor::dynamicsCE1B;
        if(matrixOptimized_){
            node.appliedMeterGain=modernComp?compressorMidGain:1.;
            node.appliedMeterWet=modernComp?node.presenceMix*node.enableMix:0.;
        }else node.appliedCompDb=modernComp?excalibur::dynamics::appliedGainDb(compressorMidGain,node.presenceMix*node.enableMix):0.;
        // LIMIT: one-knob, program-dependent optical leveling. This is NOT
        // a brickwall or true-peak limiter. Amount 0 is exact bypass.
        const double incoming=std::max(std::abs(tapM+tapS),std::abs(tapM-tapS));
        const double coeff=incoming>node.optoEnvelope?optoAttackAlpha_:
            (node.optoEnvelope>0.15?optoReleaseDeepAlpha_:optoReleaseAlpha_);
        node.optoEnvelope=coeff*node.optoEnvelope+(1.0-coeff)*incoming;
        node.limitAmount+=a*(std::clamp(c.limit,0.0,1.0)-node.limitAmount);
        // LIMIT's threshold cannot fall below -30 dBFS. At envelope
        // <= .03 (-30.46 dBFS) the original reduction is exactly zero.
        if(node.limitAmount>1.0e-7&&(!matrixOptimized_||node.optoEnvelope>.03)){
            const double amount=node.limitAmount;
            const double threshold=-6.0-24.0*amount;
            const double signalDb=20.0*std::log10(std::max(1.0e-12,node.optoEnvelope));
            const double over=std::max(0.0,signalDb-threshold);
            const double reductionDb=amount*0.70*over; // soft ~3.3:1 slope
            const double gain=matrixOptimized_&&reductionDb==0.?1.:std::pow(10.0,-reductionDb/20.0);
            // Apply leveling to the compressor-scaled contribution, not a
            // second independent subtraction from the uncompressed tap.
            m+=(gain-1.0)*compressorMidGain*tapM;
            s+=(gain-1.0)*compressorSideGain*tapS;
            greatestGr=std::max(greatestGr,reductionDb*node.enableMix*
                                             node.presenceMix);
        }
        // The final frequency-selective SIDE suppression is applied after
        // band gain and dynamics in process().
        const double active=node.presenceMix*node.enableMix;
        m=originalM+active*(m-originalM);
        s=originalS+active*(s-originalS);
    }
    // Each band's two boundary handles determine the exact frequency
    // interval for BOTH the palette and the audible bandpass.
    void updateSoloBand(int bandOrdinal) noexcept {
        const auto a=nodes_[(size_t)(2*bandOrdinal)].config.hz;
        const auto b=nodes_[(size_t)(2*bandOrdinal+1)].config.hz;
        const double low=std::min(a,b),high=std::max(a,b);
        const double phaseCenter=std::sqrt(std::max(20.0,low)*
                                           std::max(low+0.01,high));
        auto& node=nodes_[(size_t)(bandOrdinal*2)];
        node.phaseLeft.set(sr_,phaseCenter);
        node.phaseRight.set(sr_,phaseCenter);
        auto& tap=soloBands_[(size_t)bandOrdinal].filters;
        tap[0].setEdge(sr_,low,true); tap[1].setEdge(sr_,high,false);
        tap[2].setEdge(sr_,low,true); tap[3].setEdge(sr_,high,false);
        auto& gain=gainBands_[(size_t)bandOrdinal];
        gain.low=low;gain.high=high;
        if(matrixOptimized_)gain.geometry.configure(sr_,low,high);
        gain.dirty=true;
        auto& fxTap=bandTerritoryFxBands_[(size_t)bandOrdinal].filters;
        fxTap[0].setEdge(sr_,low,true);fxTap[1].setEdge(sr_,high,false);
        fxTap[2].setEdge(sr_,low,true);fxTap[3].setEdge(sr_,high,false);
        auto& mute=bandTerritoryMuteBands_[(size_t)bandOrdinal].filters;
        for(auto& filter:mute)filter.configure(sr_,low,high);
    }
    void updateFilters(int i) noexcept {
        auto& n=nodes_[(size_t)i];
        n.midEq.peak(sr_,n.config);n.sideEq.peak(sr_,n.config);
        n.midTap.tap(sr_,n.config);n.sideTap.tap(sr_,n.config);
    }
    void updateBandGain() noexcept {
        for(int bandOrdinal=0;bandOrdinal<kTerritories;++bandOrdinal){
            auto& gain=gainBands_[(size_t)bandOrdinal];
            const auto& c=nodes_[(size_t)(bandOrdinal*2)].config;
            const double target=c.enabled&&c.present?bandTerritoryGainDb_[(size_t)bandOrdinal]:0.0;
            double next=target+(gain.db-target)*bandGainAlpha_;
            if(std::abs(next-target)<1.0e-5)next=target;
            if(next==gain.db&&!gain.dirty)continue;
            gain.dirty=false;
            gain.db=next;
            scalpel::bands::TerritoryGainResponse localResponse;
            const scalpel::bands::TerritoryGainResponse* response=&localResponse;
            if(territoryCache_){
                response=&territoryCache_->get(bandOrdinal,gain.low,gain.high,next,gain.geometry);
            }else localResponse=matrixOptimized_?
                scalpel::bands::TerritoryGainResponse(gain.geometry,next):
                scalpel::bands::TerritoryGainResponse(sr_,gain.low,gain.high,next);
            if(matrixOptimized_&&!fixedMonoStage_&&c.domain==Domain::stereo){
                gain.outputPair.setResponse(*response);
                if(matrixFinalStage_)gain.auditionPair.setResponse(*response);
                if(next==0.0){gain.outputPair.reset();gain.auditionPair.reset();}
            }else if(fixedMonoStage_){
                auto& filter=gain.filters[c.domain==Domain::side?1:0];
                filter.setResponse(*response);
                if(next==0.)filter.reset();
            }else for(auto& filter:gain.filters){
                filter.setResponse(*response);
                if(next==0.0)filter.reset();
            }
        }
    }
    static double spaceToWidth(double space) noexcept {
        return space<=50.0?space/50.0:1.0+(space-50.0)/100.0;
    }
    static double follow(double env,double level,double attack,double release) noexcept {
        const double coefficient=level>env?attack:release;
        return coefficient*env+(1.0-coefficient)*level;
    }
    static double compressGain(double env,double thresholdDb,double ratio,
                               Compressor profile) noexcept {
        const double level=20.0*std::log10(std::max(1e-12,env));
        // Soft knee specifically for opto/tube; FET intentionally firmer.
        const double knee=profile==Compressor::fet4?2.0:8.0;
        const double over=level-thresholdDb;
        const double gainReduction=over<=-knee*0.5?0.0:
            over>=knee*0.5?(1.0-1.0/ratio)*over:
            (1.0-1.0/ratio)*std::pow(over+knee*0.5,2.0)/(2.0*knee);
        return std::pow(10.0,-std::max(0.0,gainReduction)/20.0);
    }
    void measureUnchanged(const float* l,const float* r,std::size_t n) noexcept {
        double a=0,b=0,c=0,mid=0,side=0;
        for(std::size_t i=0;i<n;++i){
            const double L=l[i],R=r[i],m=(L+R)*0.5,s=(L-R)*0.5;
            a+=L*L;b+=R*R;c+=L*R;mid+=m*m;side+=s*s;
        }
        const double count=(double)n;
        meter_.correlation=(a>1e-20&&b>1e-20)?
                           std::clamp(c/std::sqrt(a*b),-1.0,1.0):1.0;
        meter_.midRms=std::sqrt(mid/count);
        meter_.sideRms=std::sqrt(side/count);
        meter_.spaceApplied=1.0;meter_.largestGrDb=0.0;
    }
    std::array<Node,kNodes> nodes_{};
    struct BandFilterBank { std::array<Filter,4> filters; };
    struct BandMuteFilterBank {
        std::array<scalpel::experimental::CrossfadedBandStop,2> filters;
    };
    std::array<BandFilterBank,kTerritories> soloBands_{};
    struct BandGain {
        double low=20.0,high=20000.0;
        std::array<scalpel::bands::TerritoryGainFilter,4> filters;
        scalpel::bands::TerritoryGainGeometry geometry{};
        scalpel::bands::TerritoryGainPair outputPair{},auditionPair{};
        double db=0.0;
        bool dirty=true;
    };
    std::array<BandGain,kTerritories> gainBands_{};
    std::array<BandFilterBank,kTerritories> bandTerritoryFxBands_{};
    std::array<BandMuteFilterBank,kTerritories> bandTerritoryMuteBands_{};
    std::array<double,kTerritories> bandTerritoryGainDb_{};
    std::array<double,kTerritories> bandTerritoryQ_{1.,1.,1.,1.,1.,1.,1.};
    std::array<bool,kTerritories> bandTerritoryMono_{};
    int gainCountdown_=0;
    double gainSmoothingAlpha_=0.99,bandGainAlpha_=0.99;
    double releaseMemoryAttack_=0.99,releaseMemoryDecay_=0.99;
    double optoAttackAlpha_=0.998,optoReleaseAlpha_=0.9999,optoReleaseDeepAlpha_=0.99998;
    unsigned bandSoloMask_=0;
    double denseRelease_=0.99,fastProfileSustainRelease_=0.99;
    double sr_=48000.0,correlationAlpha_=0.999,sideAlpha_=0.99,phaseAnalysisAlpha_=0.999;
    double globalMidPower_=0.0,globalSidePower_=0.0,appliedSpace_=1.0,grMax_=0.0;
    double space_=50.0;
    bool mono_=false,haveConfig_=false;
    unsigned previousBandSoloMask_=0;
    int soloFadeLeft_=0,soloFadeTotal_=1;
    std::array<double,kTerritories> bandSoloMix_{},soloStartBands_{};
    double normalSoloMix_=1.0,soloStartNormal_=1.0;
    bool matrixOptimized_=false,fixedMonoStage_=false,matrixFinalStage_=true;
    scalpel::bands::TerritoryGainCache* territoryCache_=nullptr;
    Meter meter_{};
};
} // namespace prism::bands::v2
