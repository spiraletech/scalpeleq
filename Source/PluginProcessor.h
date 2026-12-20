#pragma once
#include <bit>
#include "SurgeryWeatherMeasurement.h"
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include "PrismLabAnalyzer.h"
#include "ScalpelAnalyzerHealth.h"
#include "ScalpelLoudness.h"
#include "RootsAudioEngine.h"
#include "ExcaliburPolyMatrix.h"
#include <memory>
#include "ExcaliburDecayAdapter.h"
#include "ScalpelBandModel.h"
#include "SurgeryCarveEngine.h"
#include "ScalpelLifecycleTrace.h"

class PRISMVSTAudioProcessor final : private scalpel::lifecycle::Tail,
                                    public juce::AudioProcessor,
                                    private juce::AudioProcessorValueTreeState::Listener,
                                    private juce::AsyncUpdater
{
public:
    static constexpr int numSections = 7;
    static constexpr int numCrossovers = numSections - 1;
    static constexpr int spectrumBins = 512;
    static constexpr int labBars = prism::analysis::LabBands::count;

    PRISMVSTAudioProcessor();
    ~PRISMVSTAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter("surgery_bypass"); }

    const juce::String getName() const override { return "SCALPEL +"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool savePreset(const juce::File&);
    bool loadPreset(const juce::File&);
    void switchComparison();
    void copyComparison();
    int comparisonSlot() const noexcept { return comparisonSlot_; }
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    scalpel::lifecycle::Tail afterApvts_{"processor APVTS destroyed",this};
    juce::AudioProcessorValueTreeState apvts;
    scalpel::lifecycle::Tail beforeApvts_{"processor APVTS destruction next",this};

    float getInputPeakDb() const noexcept { return inputPeakDb.load(); }
    float getPeakDb() const noexcept { return peakDb.load(); }
    float getPeakHoldDb() const noexcept { return heldPeak(numSections); }
    float getChannelPeakDb(int channel) const noexcept {
        return channelPeakDb[(size_t)juce::jlimit(0, 1, channel)].load();
    }
    void resetPeakHold() noexcept {
        bandPeakEpoch_.fetch_add(1, std::memory_order_acq_rel);
    }
    float getGainReductionDb() const noexcept { return gainReductionDb.load(); }
    scalpel::loudness::LiveMeterReading getLoudnessWindows() const noexcept {return loudLivePublication_.read();}
    scalpel::loudness::IntegratedMeterReading getIntegratedLoudnessReading() const noexcept {
        auto r=loudIntegratedPublication_.read();
        if(loudEnergyQueue_.failed()){r.valid=false;r.lufs=scalpel::loudness::floorDb;}
        return r;
    }
    float getLufsMomentary() const noexcept {return getLoudnessWindows().momentary;}
    float getLufsShort() const noexcept {return getLoudnessWindows().shortTerm;}
    bool isLufsMomentaryValid() const noexcept {return getLoudnessWindows().momentaryValid;}
    bool isLufsShortValid() const noexcept {return getLoudnessWindows().shortValid;}
    float getLufsIntegrated() const noexcept {return getIntegratedLoudnessReading().lufs;}
    bool isLufsIntegratedValid() const noexcept {return getIntegratedLoudnessReading().valid;}
    void copySpectrum(std::array<float, spectrumBins>& destination) const noexcept;
    void copyPrismLabBars(std::array<float, labBars>& db,
                          std::array<float, labBars>& peakDb) const noexcept;
    // Worker/message-thread snapshot: values and measured projection are paired.
    void copyPrismLabBars(std::array<float, labBars>& db,
                          std::array<float, labBars>& peakDb, int& measuredDomain,
                          scalpel::analysis::AnalyzerFrameContext* context=nullptr) const noexcept;
    // Display/diagnostics only: false before a complete frame or after loss.
    bool isAnalyzerFrameCurrent() const noexcept;
    // Read-only diagnostics for a Windows baseline harness; never used for DSP.
    scalpel::analysis::AnalyzerHealthSnapshot getAnalyzerHealth() const noexcept {
        return analyzerHealth_.snapshot();
    }
    // UI-thread consumer; producer is the existing analysis worker.
    bool readWeather(surgery::weather::Snapshot& frame) noexcept {
        return weatherSnapshots_.latest(frame)&&
            frame.analyzerEpoch==analyzerEpoch_.load(std::memory_order_acquire)&&
            frame.analyzerFirst>=analyzerTransport_.lossEnd();
    }
    void beginWeatherConsumer() noexcept {if(weatherConsumers_.load()==0){surgery::weather::Snapshot discard;weatherSnapshots_.latest(discard);}weatherConsumers_.fetch_add(1);}
    void endWeatherConsumer() noexcept {weatherConsumers_.fetch_sub(1);}
    float getStereoActivity(int section) const noexcept
    {
        return stereoActivity[(size_t)juce::jlimit(0, numSections - 1, section)].load();
    }
    int getActiveSoloSection() const noexcept;
    unsigned getBandSoloMask(int logicalDomain=-1) const noexcept;
    unsigned getAuditionSoloMask() const noexcept;
    void selectMasterMonitor(int domain);
    scalpel::bands::Model magneticBandModel() const noexcept; // message thread only
    void setMagneticBandModel(const scalpel::bands::Model&); // message thread only

    static juce::String sectionId(int section, const juce::String& suffix);
    static juce::String crossoverId(int crossover);
    static juce::String bandNodeId(int node, const juce::String& suffix);
    static juce::String carveId(int bandOrdinal, int slot, const juce::String& suffix);
    static juce::String carveBankId(int band,int slot,int bank,const juce::String& suffix);
    // R13.1 research: append-only memory, not yet bound to the active editor/DSP.
    static juce::String polyBandBankId(int band,int bank,const juce::String& suffix);
    juce::String polyBandId(int band,int logicalDomain,const juce::String& suffix) const;
    juce::String polyCarveId(int band,int slot,int logicalDomain,const juce::String& suffix) const;
    // Research gate: set only while transport is stopped, before prepareToPlay.
    void setPolyMatrixForDiagnostics(bool enabled,bool upgradeLegacyOnRecall=false);
    bool isPolyMatrixActive() const noexcept {return polyMatrixEnabled_.load();}
    int getPolyBandLegacyDomain(int band) const noexcept {
        return band>=0&&band<numSections?polyBandLegacyDomain_[(size_t)band].load():-1;
    }
    juce::String domainCarveId(int band,int slot,int domain,const juce::String& suffix) const;
    juce::String editCarveId(int band,int slot,const juce::String& suffix) const {
        return domainCarveId(band,slot,getCarveEditDomain(),suffix);
    }
    int getCarveEditDomain() const noexcept {return carveEditDomain_.load();}
    void setCarveEditDomain(int d) noexcept {
        const int domain=juce::jlimit(0,3,d);
        carveEditDomain_.store(domain);
        if(isPolyMatrixActive())setAnalyzerDomain(domain==3?0:domain);
    }
    juce::String editBandId(int band,const juce::String& suffix) const {
#if defined(SCALPEL_POLY_RESEARCH_BUILD)
        if(!isPolyMatrixActive())return polyBandBankId(band,0,suffix);
#endif
        return polyBandId(band,getCarveEditDomain(),suffix);
    }
    juce::String editBandSwitchId(int band,const juce::String& suffix) const {
        return isPolyMatrixActive()?polyBandId(band,getCarveEditDomain(),suffix):
                                    bandTerritoryControlId(band,suffix);
    }
    unsigned getCarveRouteRevision() const noexcept {return carveRouteRevision_.load();}
    float getEditCarveGainDb(int band,int slot) const;
    bool isCarveOccupied(int band,int slot,int domain) const;
    int freeCarveSlot(int band,int domain) const;
    int addNeutralCarve(int band,int domain,double hz);
    void setCarveOccupied(int band,int slot,int domain);
    void removeCarve(int band,int slot,int domain);
    // Message-thread, host-automatable node resets used by the graph double-click.
    bool resetBandTerritoryBoundary(int node);
    bool resetCarveNode(int bandOrdinal, int slot);
    static juce::String bandTerritorySoloId(int bandOrdinal);
    static juce::String bandTerritoryGainId(int bandOrdinal);
    static juce::String bandTerritoryControlId(int bandOrdinal, const juce::String& suffix);
    static juce::String bandMuteId(int band);
    prism::bands::v2::Meter getBandsMeter() const noexcept {
        return { bandTerritoryMeters[0].load(), bandTerritoryMeters[1].load(), bandTerritoryMeters[2].load(),
                 bandTerritoryMeters[3].load(), bandTerritoryMeters[4].load() };
    }
    void setAnalyzerDomain(int domain) noexcept { analyzerDomain_.store(juce::jlimit(0,2,domain)); }
    // Historical host routing is kept for legacy sessions only.
    int getMasterDomain() const noexcept {
        return isPolyMatrixActive()?0:juce::roundToInt(masterDomainValue_->load());
    }
    // MATRIX edit selection also determines post-cascade audition. All
    // four EQ stages remain live. MASTER/STEREO monitor the full mix.
    int getOutputMonitorDomain() const noexcept {
        if(!isPolyMatrixActive())return getMasterDomain();
        const int d=getCarveEditDomain();
        return d==1||d==2?d:0;
    }
    int getAnalyzerDomain() const noexcept { return measuredAnalyzerDomain_.load(); }
    bool wantsInputAnalysis() const noexcept {return inputAnalysis_.load();}
    void setInputAnalysis(bool input) noexcept {inputAnalysis_.store(input);}

    float getCarveGainDb(int bandOrdinal,int slot) const noexcept {
        const auto index=(size_t)(bandOrdinal*4+slot);
        const auto signedGain=carveGainParameters[index]->load();
        return signedGain!=0.f?signedGain:-carveParameters[index][2]->load();
    }
    float getBandPeakDb(int bandOrdinal) const noexcept {
        if(bandOrdinal<0||bandOrdinal>=numSections)return -144.f;
        return isPolyMatrixActive()?matrixPeakDb_[(size_t)(getCarveEditDomain()*numSections+bandOrdinal)].load():
                                    bandPeakDb_[(size_t)bandOrdinal].load();
    }
    float getHeldBandPeakDb(int bandOrdinal) const noexcept {
        if(bandOrdinal<0||bandOrdinal>=numSections)return -144.f;
        return heldPeak(isPolyMatrixActive()?numSections+1+getCarveEditDomain()*numSections+bandOrdinal:bandOrdinal);
    }
    std::array<float,3> getBandDynamics(int bandOrdinal) const noexcept {
        const auto& values=bandDynamics_[(size_t)juce::jlimit(0,numSections-1,bandOrdinal)];
        return {values[0].load(std::memory_order_relaxed),values[1].load(std::memory_order_relaxed),
                values[2].load(std::memory_order_relaxed)};
    }
    float getBandAppliedCompDb(int band) const noexcept {return bandAppliedCompDb_[(size_t)juce::jlimit(0,numSections-1,band)].load(std::memory_order_relaxed);}
    std::uint64_t getBandPeakRevision() const noexcept {
        return bandPeakRevision_.load(std::memory_order_acquire);
    }
    static const char* sectionName(int section) noexcept;

private:
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
        float a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        float process(float x) noexcept;
        void reset() noexcept { z1 = z2 = 0.0f; }
        void setFirstOrderLowPass(double sampleRate, float frequency) noexcept;
        void setFirstOrderHighPass(double sampleRate, float frequency) noexcept;
        void setSecondOrderLowPass(double sampleRate, float frequency, float q) noexcept;
        void setSecondOrderHighPass(double sampleRate, float frequency, float q) noexcept;
        void setFirstOrderAllPass(double sampleRate, float frequency) noexcept;
        void setSecondOrderAllPass(double sampleRate, float frequency, float q) noexcept;
    };

    // A fixed 36 dB/oct Linkwitz-Riley-style electrical crossover:
    // two cascaded 3rd-order Butterworth sections on each branch.
    // The high branch is polarity-corrected so low+high is all-pass / flat magnitude.
    struct LR6Splitter
    {
        std::array<Biquad, 4> low;
        std::array<Biquad, 4> high;

        void reset() noexcept;
        void setCutoff(double sampleRate, float frequency) noexcept;
        void process(float x, float& lowOut, float& highOut) noexcept;
    };

    // The low+high sum of an LR6 split is a 3rd-order all-pass. Applying this
    // to earlier bands phase-aligns a serial multiband bank without changing magnitude.
    struct ThirdOrderAllPass
    {
        Biquad first;
        Biquad second;

        void reset() noexcept;
        void setCutoff(double sampleRate, float frequency) noexcept;
        float process(float x) noexcept;
    };

    struct SectionState
    {
        float envelope = 0.0f;
        float gainReductionDb = 0.0f;
    };

    std::array<std::array<LR6Splitter, 2>, numCrossovers> splitters;
    std::array<std::array<std::array<ThirdOrderAllPass, 2>, numSections>, numCrossovers> compensators;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>, numCrossovers> crossoverSmoothers;
    std::array<SectionState, numSections> sectionStates;
    std::array<juce::MemoryBlock, 2> comparisonStates;
    int comparisonSlot_ = 0;
    struct BandTerritoryParameters {
        // Legacy indices 0..11 are frozen for recall; the new COLOR DYNAMIC,
        // PHASE, and optical LIMIT controls append without reordering them.
        // Presence is appended at index 16. BAND OFF remains index 2 and
        // bypasses local effects; independent MUTE owns spectral removal.
        std::array<std::atomic<float>*, 17> values {};
    };
    std::array<BandTerritoryParameters, numSections> bandTerritoryParameters;
    std::array<std::array<std::atomic<float>*, 2>, 14> nodeParameters {};
    std::array<std::atomic<float>*,28> carveGainParameters {};
    std::array<std::atomic<float>*,numSections> dynamicsModeParameters {}, dynamicsOffsetParameters {}, dynamicsRatioParameters {};
    std::array<std::atomic<float>*,numSections> bandMuteParameters {}, bandQParameters {};
    std::array<std::array<std::atomic<float>*, 7>, 28> carveParameters {};
    std::array<std::array<std::atomic<float>*,10>,84> omnisCarveParameters_{};
    std::array<std::atomic<int>,28> legacyCarveRoute_{};
    std::array<std::atomic<int>,numSections> polyBandLegacyDomain_{};
    std::array<std::array<std::atomic<float>*,12>,28> polyBandParameters_{};
    std::array<std::array<std::atomic<float>*,10>,28> polyMasterCarveParameters_{};
    std::unique_ptr<excalibur::poly::Matrix> polyMatrix_;
    std::atomic<bool> polyMatrixEnabled_{false};
    // Fixed at construction in the four-bank research VST3. Legacy-only
    // production and diagnostic callers keep their original recall policy.
    bool polyUpgradeLegacyOnRecall_=false;
    void processPolyMatrix(juce::AudioBuffer<float>& buffer,unsigned soloMask,int monitorDomain) noexcept;
    std::atomic<int> carveEditDomain_{3};
    std::atomic<unsigned> carveRouteRevision_{0};
    std::atomic<float>* engineMode = nullptr;
    std::atomic<float>* bypassValue = nullptr;
    std::atomic<float>* trimValue = nullptr;
    std::atomic<float>* masterDomainValue_ = nullptr;
    std::array<std::atomic<double>, 5> bandTerritoryMeters { 1.0, 0.0, 0.0, 1.0, 0.0 };
    std::array<std::atomic<float>,numSections> bandPeakDb_ {};
    std::array<std::atomic<float>,numSections*4> matrixPeakDb_ {};
    std::array<std::array<std::atomic<float>,3>,numSections> bandDynamics_ {};
    std::array<std::atomic<float>,numSections> bandAppliedCompDb_ {};
    // Each published hold carries its reset epoch, so an in-flight audio block
    // cannot repopulate a cleared reading from before RESET.
    std::atomic<std::uint32_t> bandPeakEpoch_ {1};
    std::array<std::atomic<std::uint64_t>,numSections+1+numSections*4> heldPeaks_ {};
    float heldPeak(int index) const noexcept;
    void recordPeak(int index, float peak, std::uint32_t epoch) noexcept;
    std::atomic<std::uint64_t> bandPeakRevision_ {0};
    juce::SmoothedValue<float> outputTrimSmoother, bypassMix, masterMidGain_, masterSideGain_;
    juce::AudioBuffer<float> dryScratch;
    bool wetAsleep_=false; // audio thread only
    int warmupRemaining_=0;
    int previousAnalyzerSource_=-1;
    // Internal calibration tap only; normal monitoring uses processed output.
    std::atomic<bool> inputAnalysis_{false};
    void resetWetPathForWake() noexcept;
    void processAudioBlock(juce::AudioBuffer<float>&,bool hostBypass);
    prism::bands::v2::Engine bandTerritoriesEngine;
    std::array<std::atomic<float>*,numSections> decayParameters_{};
    excalibur::orca::NativeDecay decay_;
    std::unique_ptr<std::array<excalibur::orca::NativeDecay,4>> polyDecay_;
    void resetTrackOwners() noexcept;
    surgery::CarveEngine carveEngine, signedCarveEngine, localShapeEngine_;
    std::array<std::atomic<float>, numSections> stereoActivity {};
    std::array<juce::String, numSections> soloParameterIds {};
    std::array<juce::String, numSections> bandSoloParameterIds {};
    std::array<juce::String, 14> magneticFrequencyParameterIds {};
    std::array<juce::String, 28> magneticStateParameterIds {};
    scalpel::bands::Model realtimeBandModel_; // audio thread only
    std::atomic<unsigned> magneticEditSequence { 0 };
    scalpel::bands::Model lastValidBandModel_;
    // Non-automatable editor metadata has an explicit owner and XML codec.
    // Atomic slots also allow host state recall outside the message thread.
    std::array<std::atomic<int>,14> magneticReleased_ {},magneticFormer_ {};
    void writeMagneticMetadata(juce::XmlElement&) const;
    void readMagneticMetadata(const juce::XmlElement&) noexcept;
    bool sanitizingMagneticState_ = false; // message thread only
    std::atomic<int> latestSoloSection { -1 };

    scalpel::loudness::StereoWeighting loudWeighting_;
    scalpel::loudness::Windows loudWindows_;

    static constexpr int fftOrder = 12;
    static constexpr int fftSize = 1 << fftOrder;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> fftWindow { fftSize, juce::dsp::WindowingFunction<float>::hann };
    // Display update cadence improves without adding audio path latency.
    static constexpr int fftHopSize = 384;
    static constexpr int analyzerQueueSize = 65536;

    class AnalyzerWorker final : public juce::Thread
    {
    public:
        explicit AnalyzerWorker(PRISMVSTAudioProcessor& ownerIn)
            : juce::Thread("PRISM Analyzer"), owner(ownerIn) {}
        void run() override { owner.runAnalyzerThread(); }

    private:
        PRISMVSTAudioProcessor& owner;
    };

    static constexpr int analyzerDescriptorCount=8192;
    using AnalyzerTransport=scalpel::analysis::CompactAnalyzerTransport<analyzerQueueSize,analyzerDescriptorCount>;
    static_assert(AnalyzerTransport::payloadBytes==768u*1024u);
    AnalyzerTransport analyzerTransport_;
    std::uint64_t analyzerLayoutRevision_=1; // producer only
    bool analyzerLayoutPublished_=false; // producer only
    scalpel::analysis::AnalyzerLayoutPublication analyzerLayoutPublication_;
    std::atomic<std::uint64_t> analyzerEpoch_{0};
    bool analyzerChunkSoloMixed_=false; // producer only
    scalpel::analysis::RoutingWindow<fftSize> analyzerRoutingWindow_; // worker only
    scalpel::analysis::AnalyzerFrameContext publishedAnalyzerContext_{}; // publication mutex
    scalpel::analysis::AnalyzerContinuity<fftSize,fftHopSize> analyzerContinuity_; // worker only
    juce::WaitableEvent analyzerEvent;
    AnalyzerWorker analyzerWorker { *this };
    scalpel::analysis::AnalyzerHealth analyzerHealth_;

    std::array<float, fftSize> fftFifo {}, fftRightFifo {};
    std::array<float, fftSize / 2 + 1> leftSpectralPower {};
    std::array<float, fftSize * 2> fftData {};
    int fftWritePos = 0;
    std::uint64_t publishedAnalyzerFirst_=0; // publication mutex
    bool publishedAnalyzerValid_=false; // publication mutex
    std::array<std::atomic<float>, spectrumBins> spectrum {};
    // Publication mutex is used only by analyzer worker, non-realtime lifecycle
    // and display readers. Never acquire it in processBlock or enqueue.
    mutable std::mutex analyzerPublicationMutex_;
    // Retain legacy accessors; complete frames are published under the mutex.
    prism::analysis::LabBands labAnalyzer;
    std::atomic<int> analyzerDomain_ { 0 }, measuredAnalyzerDomain_ { 0 };
    int lastAnalyzerDomain_ = 0; // worker only once prepared
    std::array<std::atomic<float>, labBars> labDb {};
    std::array<std::atomic<float>, labBars> labPeakDb {};

    surgery::weather::Measurement weatherMeasurement_;
    surgery::weather::SnapshotQueue<surgery::weather::Snapshot> weatherSnapshots_;
    std::atomic<unsigned> weatherConsumers_{0};
    std::atomic<float>* weatherModeValue_=nullptr;
    std::atomic<float>* weatherFillValue_=nullptr;
    std::atomic<float>* visualStyleValue_=nullptr;
    std::atomic<float>* jukeModeValue_=nullptr;
    double weatherWindowSum_=4096,weatherWindowEnergy_=6144,weatherSeconds_=0;
    bool weatherWasEnabled_=false;
    void prepareWeatherAnalysis();
    void publishWeatherAnalysis();
    double currentSampleRate = 44100.0;
    // Dedicated meter transport, independent of visual FFT loss.
    scalpel::loudness::EnergyQueue<1024> loudEnergyQueue_;
    scalpel::loudness::IntegratedHistory loudIntegratedHistory_;
    std::size_t loudLastPublished_=0; // worker only
    double loudLastPublishMs_=0.; // worker only
    void updateIntegratedOnWorker(bool final=false) noexcept;

    std::atomic<float> inputPeakDb { -144.0f };
    std::atomic<float> peakDb { -144.0f };
    std::array<std::atomic<float>, 2> channelPeakDb {{ -144.0f, -144.0f }};
    std::atomic<float> gainReductionDb { 0.0f };
    scalpel::loudness::LiveMeterPublication loudLivePublication_;
    scalpel::loudness::IntegratedMeterPublication loudIntegratedPublication_;

    void parameterChanged(const juce::String& parameterID, float newValue) override;
    // Access processingPrepared_ only under AudioProcessor::getCallbackLock().
    bool processingPrepared_=false;
    // Only non-audio lifecycle methods take this; never hold the audio
    // callback lock while acquiring it or joining the analyzer.
    std::mutex lifecycleMutex_;
    std::atomic<bool> shuttingDown_{false};
    void handleAsyncUpdate() override;
    void reconcileExclusiveSolo(); // only invoked on message thread
    void sanitizeMagneticBandState(); // message thread only
    scalpel::bands::Model readMagneticBandModel() const noexcept;
    void sanitizeCrossovers();
    void updateCrossoverCoefficients(int blockSamples);
    void processSevenSectionEngine(juce::AudioBuffer<float>& buffer);
    unsigned bandSoloMaskForSnapshot(int domain,bool matrix,unsigned presentMask) const noexcept;
    void processBandsEngine(juce::AudioBuffer<float>& buffer, std::uint32_t bandPeakEpoch,int editDomain,int monitorDomain,bool usePoly);
    void updateMeters(const juce::AudioBuffer<float>& buffer, std::uint32_t bandPeakEpoch);
    void pushAnalyzerSamples(const juce::AudioBuffer<float>& buffer, scalpel::analysis::RoutingContext context);
    void runAnalyzerThread();
    void consumeAnalyzerSample(float left, float right, std::uint64_t position, scalpel::analysis::RoutingContext context);
    void renderSpectrumFrame();

    static float read(const juce::AudioProcessorValueTreeState& state, const juce::String& id);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PRISMVSTAudioProcessor)
};
