#include "ScalpelVisualDefaults.h"
#include "PluginProcessor.h"
#include "ScalpelLifecycleTrace.h"
#include "ExcaliburCarveRouting.h"
#include "RootsEditor.h"
#include "PluginEditor.h"
#include <cmath>
#include <charconv>

namespace
{
constexpr float kFloorDb = -144.0f;
constexpr std::array<float, PRISMVSTAudioProcessor::numCrossovers> kDefaultCrossovers {
    60.0f, 120.0f, 250.0f, 500.0f, 2000.0f, 6000.0f
};

inline float toDb(float g) { return juce::Decibels::gainToDecibels(g, kFloorDb); }
inline float toGain(float d) { return juce::Decibels::decibelsToGain(d); }

inline float safeFrequency(double sampleRate, float frequency)
{
    return juce::jlimit(20.0f, (float)(sampleRate * 0.45), frequency);
}

// Hosts may send fractional normalized values even for a boolean parameter.
class BandPresenceParameter final : public juce::AudioParameterBool
{
public:
    using juce::AudioParameterBool::AudioParameterBool;

private:
    float getValue() const override { return get() ? 1.0f : 0.0f; }
};

bool finiteParameterState(const juce::XmlElement& xml,
                          const juce::AudioProcessorValueTreeState& parameters)
{
    for(auto* child=xml.getFirstChildElement();child!=nullptr;child=child->getNextElement()) {
        const auto id=child->getStringAttribute("id");
        bool transitionalMute=false;
        for(int band=0;band<PRISMVSTAudioProcessor::numSections;++band)
            transitionalMute|=id==PRISMVSTAudioProcessor::bandTerritoryControlId(band,"mute");
        if(parameters.getParameter(id)==nullptr&&!transitionalMute)continue;
        const auto text=child->getStringAttribute("value").trim();
        const auto* begin=text.toRawUTF8();
        const auto* end=begin+text.getNumBytesAsUTF8();
        double value=0;
        const auto parsed=std::from_chars(begin,end,value);
        if(parsed.ec!=std::errc{}||parsed.ptr!=end||!std::isfinite(value)||!std::isfinite((float)value))return false;
    }
    return true;
}
}

const char* PRISMVSTAudioProcessor::sectionName(int section) noexcept
{
    static constexpr std::array<const char*, numSections> names {
        "BAND 1", "BAND 2", "BAND 3", "BAND 4",
        "BAND 5", "BAND 6", "BAND 7"
    };
    return names[(size_t)juce::jlimit(0, numSections - 1, section)];
}

juce::String PRISMVSTAudioProcessor::sectionId(int section, const juce::String& suffix)
{
    return "section" + juce::String(section + 1) + "_" + suffix;
}

juce::String PRISMVSTAudioProcessor::bandTerritoryControlId(int bandOrdinal,const juce::String& suffix)
{
    return "roots_root" + juce::String(bandOrdinal + 1) + "_" + suffix;
}

juce::String PRISMVSTAudioProcessor::bandMuteId(int band)
{
    return "band" + juce::String(band + 1) + "_mute";
}

juce::String PRISMVSTAudioProcessor::bandTerritoryGainId(int bandOrdinal)
{
    return "roots_root" + juce::String(bandOrdinal + 1) + "_gain_db";
}

juce::String PRISMVSTAudioProcessor::bandTerritorySoloId(int bandOrdinal)
{
    return "roots_root" + juce::String(bandOrdinal + 1) + "_solo";
}

juce::String PRISMVSTAudioProcessor::carveId(int bandOrdinal,int slot,const juce::String& suffix)
{
    return "surgery_carve_r"+juce::String(bandOrdinal+1)+"_c"+juce::String(slot+1)+"_"+suffix;
}

juce::String PRISMVSTAudioProcessor::carveBankId(int band,int slot,int bank,const juce::String& suffix)
{
    return bank==0?carveId(band,slot,suffix):carveId(band,slot,"omnis"+juce::String(bank)+"_"+suffix);
}
juce::String PRISMVSTAudioProcessor::polyBandBankId(int band,int bank,const juce::String& suffix)
{
    if(band<0||band>=numSections||bank<0||bank>=excalibur::routing::polyDomains)return {};
    return bank==0?bandTerritoryControlId(band,suffix):
        bandTerritoryControlId(band,"poly"+juce::String(bank)+"_"+suffix);
}
juce::String PRISMVSTAudioProcessor::polyBandId(int band,int logicalDomain,const juce::String& suffix) const
{
    return polyBandBankId(band,excalibur::routing::polyStorage(getPolyBandLegacyDomain(band),logicalDomain),suffix);
}
juce::String PRISMVSTAudioProcessor::polyCarveId(int band,int slot,int logicalDomain,const juce::String& suffix) const
{
    if(band<0||band>=numSections||slot<0||slot>=4)return {};
    const int legacy=legacyCarveRoute_[(size_t)(band*4+slot)].load();
    const int bank=excalibur::routing::polyStorage(legacy,logicalDomain);
    return bank<0?juce::String{}:carveBankId(band,slot,bank,suffix);
}
juce::String PRISMVSTAudioProcessor::domainCarveId(int band,int slot,int domain,const juce::String& suffix) const
{
#if defined(SCALPEL_POLY_RESEARCH_BUILD)
    // Old sessions retain the original three-bank edit/processing contract.
    if(!isPolyMatrixActive()&&domain==3)domain=0;
#endif
    return polyCarveId(band,slot,domain,suffix);
}
float PRISMVSTAudioProcessor::getEditCarveGainDb(int band,int slot) const
{
    const auto gain=read(apvts,editCarveId(band,slot,"gain_db"));
    return gain!=0.f?gain:-read(apvts,editCarveId(band,slot,"depth"));
}
bool PRISMVSTAudioProcessor::isCarveOccupied(int band,int slot,int domain) const
{
    if(band<0||band>=7||slot<0||slot>=4||domain<0||domain>3)return true;
    const auto id=[&](const char* field){return domainCarveId(band,slot,domain,field);};
    if(read(apvts,id("occupied"))>=.5f||read(apvts,id("on"))>=.5f)return true;
    // Preserve modified disabled legacy records. Compare against the actual
    // registered, quantized defaults instead of an independently computed Hz.
    for(const auto* field:{"hz","gain_db","depth","q","threshold","dynamic","steepness","filter_type"}){
        auto* p=apvts.getParameter(id(field));
        if(!p)return true;
        const auto& range=p->getNormalisableRange();
        const float expected=range.snapToLegalValue(p->convertFrom0to1(p->getDefaultValue()));
        const float actual=range.snapToLegalValue(p->convertFrom0to1(p->getValue()));
        // A single parameter quantization cell is not evidence of occupancy.
        const float tolerance=std::max(range.interval*.51f,4.f*std::numeric_limits<float>::epsilon()*std::max(1.f,std::abs(expected)));
        if(std::abs(actual-expected)>tolerance)return true;
    }
    return false;
}
int PRISMVSTAudioProcessor::freeCarveSlot(int band,int domain) const
{
    if(band<0||band>=7||domain<0||domain>3)return -1;
    for(int slot=0;slot<4;++slot)if(!isCarveOccupied(band,slot,domain))return slot;
    return -1;
}
void PRISMVSTAudioProcessor::setCarveOccupied(int band,int slot,int domain)
{
    if(band<0||band>=7||slot<0||slot>=4||domain<0||domain>3)return;
    if(auto* p=apvts.getParameter(domainCarveId(band,slot,domain,"occupied"))){
        if(p->getValue()>=.5f)return;
        p->beginChangeGesture();p->setValueNotifyingHost(1.f);p->endChangeGesture();
    }
}
int PRISMVSTAudioProcessor::addNeutralCarve(int band,int domain,double hz)
{
    if(band<0||band>=7||domain<0||domain>3||!std::isfinite(hz))return -1;
    const auto layout=magneticBandModel();const auto& b=layout.bands[(size_t)band];
    if(!b.present||hz<b.left||hz>b.right)return -1;
    const int slot=freeCarveSlot(band,domain);if(slot<0)return -1;
    const auto assign=[&](const char* field,float value){
        if(auto* p=apvts.getParameter(domainCarveId(band,slot,domain,field))){
            p->beginChangeGesture();p->setValueNotifyingHost(p->convertTo0to1(value));p->endChangeGesture();
        }
    };
    assign("on",0);assign("hz",(float)hz);assign("gain_db",0);assign("depth",0);
    assign("q",surgery::precision::defaultCarveQ);assign("dynamic",0);assign("threshold",-24);assign("steepness",0);assign("filter_type",0);
    setCarveOccupied(band,slot,domain);assign("on",1);
    return slot;
}
void PRISMVSTAudioProcessor::removeCarve(int band,int slot,int domain)
{
    if(band<0||band>=7||slot<0||slot>=4||domain<0||domain>3)return;
    for(const auto* field:{"on","gain_db","depth","hz","q","dynamic","threshold","steepness","filter_type","occupied"})
        if(auto* p=apvts.getParameter(domainCarveId(band,slot,domain,field))){
            p->beginChangeGesture();p->setValueNotifyingHost(p->getDefaultValue());p->endChangeGesture();
        }
}

bool PRISMVSTAudioProcessor::resetBandTerritoryBoundary(int node)
{
    if(node<0||node>=prism::bands::v2::kNodes)return false;
    if(auto* parameter=apvts.getParameter(bandNodeId(node,"hz"))) {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(
            (float)prism::bands::v2::Engine::defaults[(size_t)node]));
        parameter->endChangeGesture();
        return true;
    }
    return false;
}

bool PRISMVSTAudioProcessor::resetCarveNode(int bandOrdinal,int slot)
{
    if(bandOrdinal<0||bandOrdinal>=surgery::kBandTerritories||slot<0||slot>=surgery::kSlots)return false;
    // Center the neutral node inside its currently edited territory.
    // The global 1 kHz factory value would land outside most BANDS.
    const float a=read(apvts,bandNodeId(bandOrdinal*2,"hz"));
    const float b=read(apvts,bandNodeId(bandOrdinal*2+1,"hz"));
    const double fraction=(slot+1.0)/5.0;
    const float low=juce::jmax(20.0f,std::min(a,b));
    const float high=juce::jmax(low,std::max(a,b));
    const float frequency=juce::jlimit(20.0f,20000.0f,
        (float)std::exp(std::log((double)low)+fraction*std::log(high/low)));
    const int editDomain=getCarveEditDomain();
    const bool poly=isPolyMatrixActive();
    const auto assign=[this,bandOrdinal,slot,editDomain,poly](const char* suffix,float value) {
        const auto id=poly?polyCarveId(bandOrdinal,slot,editDomain,suffix):carveId(bandOrdinal,slot,suffix);
        if(auto* parameter=apvts.getParameter(id)) {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
            parameter->endChangeGesture();
        }
    };
    assign("hz",frequency);
    assign("depth",0.0f);
    assign("gain_db",0.0f);
    assign("q",surgery::precision::defaultCarveQ);
    assign("threshold",-24.0f);
    assign("dynamic",0.0f);
    if(!poly)assign("domain",0.0f);
    // ON stays unchanged so the selected node does not disappear on reset.
    return true;
}

juce::String PRISMVSTAudioProcessor::bandNodeId(int node,const juce::String& suffix)
{
    return "roots_node" + juce::String(node + 1) + "_" + suffix;
}

juce::String PRISMVSTAudioProcessor::crossoverId(int crossover)
{
    return "crossover" + juce::String(crossover + 1) + "_hz";
}

float PRISMVSTAudioProcessor::read(const juce::AudioProcessorValueTreeState& state, const juce::String& id)
{
    if (auto* v = state.getRawParameterValue(id))
        return v->load();
    return 0.0f;
}

//==============================================================================
// Allocation-free filter primitives.
float PRISMVSTAudioProcessor::Biquad::process(float x) noexcept
{
    const float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
}

void PRISMVSTAudioProcessor::Biquad::setFirstOrderLowPass(double sr, float f) noexcept
{
    const float k = std::tan(juce::MathConstants<float>::pi * safeFrequency(sr, f) / (float)sr);
    const float n = 1.0f / (1.0f + k);
    b0 = k * n; b1 = b0; b2 = 0.0f;
    a1 = (k - 1.0f) * n; a2 = 0.0f;
}

void PRISMVSTAudioProcessor::Biquad::setFirstOrderHighPass(double sr, float f) noexcept
{
    const float k = std::tan(juce::MathConstants<float>::pi * safeFrequency(sr, f) / (float)sr);
    const float n = 1.0f / (1.0f + k);
    b0 = n; b1 = -n; b2 = 0.0f;
    a1 = (k - 1.0f) * n; a2 = 0.0f;
}

void PRISMVSTAudioProcessor::Biquad::setSecondOrderLowPass(double sr, float f, float q) noexcept
{
    const float k = std::tan(juce::MathConstants<float>::pi * safeFrequency(sr, f) / (float)sr);
    const float k2 = k * k;
    const float n = 1.0f / (1.0f + k / q + k2);
    b0 = k2 * n; b1 = 2.0f * b0; b2 = b0;
    a1 = 2.0f * (k2 - 1.0f) * n;
    a2 = (1.0f - k / q + k2) * n;
}

void PRISMVSTAudioProcessor::Biquad::setSecondOrderHighPass(double sr, float f, float q) noexcept
{
    const float k = std::tan(juce::MathConstants<float>::pi * safeFrequency(sr, f) / (float)sr);
    const float k2 = k * k;
    const float n = 1.0f / (1.0f + k / q + k2);
    b0 = n; b1 = -2.0f * n; b2 = n;
    a1 = 2.0f * (k2 - 1.0f) * n;
    a2 = (1.0f - k / q + k2) * n;
}

void PRISMVSTAudioProcessor::Biquad::setFirstOrderAllPass(double sr, float f) noexcept
{
    const float k = std::tan(juce::MathConstants<float>::pi * safeFrequency(sr, f) / (float)sr);
    const float a = (k - 1.0f) / (k + 1.0f);
    b0 = a; b1 = 1.0f; b2 = 0.0f;
    a1 = a; a2 = 0.0f;
}

void PRISMVSTAudioProcessor::Biquad::setSecondOrderAllPass(double sr, float f, float q) noexcept
{
    const float k = std::tan(juce::MathConstants<float>::pi * safeFrequency(sr, f) / (float)sr);
    const float k2 = k * k;
    const float n = 1.0f / (1.0f + k / q + k2);
    a1 = 2.0f * (k2 - 1.0f) * n;
    a2 = (1.0f - k / q + k2) * n;
    b0 = a2; b1 = a1; b2 = 1.0f;
}

void PRISMVSTAudioProcessor::LR6Splitter::reset() noexcept
{
    for (auto& f : low) f.reset();
    for (auto& f : high) f.reset();
}

void PRISMVSTAudioProcessor::LR6Splitter::setCutoff(double sr, float f) noexcept
{
    // One 3rd-order Butterworth = first-order + second-order Q=1.
    // Squaring it produces Linkwitz-Riley 6th order: 36 dB/oct and -6 dB at Fc.
    low[0].setFirstOrderLowPass(sr, f);
    low[1].setSecondOrderLowPass(sr, f, 1.0f);
    low[2].setFirstOrderLowPass(sr, f);
    low[3].setSecondOrderLowPass(sr, f, 1.0f);

    high[0].setFirstOrderHighPass(sr, f);
    high[1].setSecondOrderHighPass(sr, f, 1.0f);
    high[2].setFirstOrderHighPass(sr, f);
    high[3].setSecondOrderHighPass(sr, f, 1.0f);
}

void PRISMVSTAudioProcessor::LR6Splitter::process(float x, float& lowOut, float& highOut) noexcept
{
    lowOut = x;
    highOut = x;
    for (auto& f : low) lowOut = f.process(lowOut);
    for (auto& f : high) highOut = f.process(highOut);

    // LR6 branches are 180 degrees apart. Polarity-correct the high branch so
    // their electrical sum is the matching all-pass response.
    highOut = -highOut;
}

void PRISMVSTAudioProcessor::ThirdOrderAllPass::reset() noexcept
{
    first.reset();
    second.reset();
}

void PRISMVSTAudioProcessor::ThirdOrderAllPass::setCutoff(double sr, float f) noexcept
{
    first.setFirstOrderAllPass(sr, f);
    second.setSecondOrderAllPass(sr, f, 1.0f);
}

float PRISMVSTAudioProcessor::ThirdOrderAllPass::process(float x) noexcept
{
    return second.process(first.process(x));
}

//==============================================================================
PRISMVSTAudioProcessor::PRISMVSTAudioProcessor()
    : scalpel::lifecycle::Tail("processor all members and bases destroyed",this),
      AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for(int i=0;i<numSections;++i)
        decayParameters_[(size_t)i]=apvts.getRawParameterValue(bandTerritoryControlId(i,"decay"));
    const char* bandTerritoryNames[] = { "gain_db", "mono", "on", "domain", "comp", "detector", "threshold",
        "onyx_sparkle", "onyx_shine", "onyx_smooth", "onyx_tape", "solo",
        "color_dynamic", "phase", "limit_amount", "limit_on", "present" };
    for (int bandOrdinal = 0; bandOrdinal < numSections; ++bandOrdinal)
        for (int field = 0; field < 17; ++field)
            bandTerritoryParameters[(size_t)bandOrdinal].values[(size_t)field] = apvts.getRawParameterValue(bandTerritoryControlId(bandOrdinal, bandTerritoryNames[field]));
    for (int node = 0; node < 14; ++node)
        for (int field = 0; field < 2; ++field)
            nodeParameters[(size_t)node][(size_t)field] = apvts.getRawParameterValue(bandNodeId(node, field == 0 ? "hz" : "q"));
    const char* carveNames[] = { "on", "hz", "depth", "q", "threshold", "dynamic", "domain" };
    for (int bandOrdinal = 0; bandOrdinal < 7; ++bandOrdinal)
        for (int slot = 0; slot < 4; ++slot)
            for (int field = 0; field < 7; ++field)
                carveParameters[(size_t)(bandOrdinal * 4 + slot)][(size_t)field] = apvts.getRawParameterValue(carveId(bandOrdinal, slot, carveNames[field]));
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
        dynamicsModeParameters[(size_t)bandOrdinal]=apvts.getRawParameterValue(bandTerritoryControlId(bandOrdinal,"dynamics_mode"));
        dynamicsOffsetParameters[(size_t)bandOrdinal]=apvts.getRawParameterValue(bandTerritoryControlId(bandOrdinal,"comp_offset"));
        dynamicsRatioParameters[(size_t)bandOrdinal]=apvts.getRawParameterValue(bandTerritoryControlId(bandOrdinal,"comp_ratio"));
        bandMuteParameters[(size_t)bandOrdinal]=apvts.getRawParameterValue(bandMuteId(bandOrdinal));
        bandQParameters[(size_t)bandOrdinal]=apvts.getRawParameterValue(bandTerritoryControlId(bandOrdinal,"band_q"));
        for(int slot=0;slot<4;++slot)
            carveGainParameters[(size_t)(bandOrdinal*4+slot)]=apvts.getRawParameterValue(carveId(bandOrdinal,slot,"gain_db"));
    }
    constexpr const char* omnisFields[]{"on","hz","depth","q","threshold","dynamic","gain_db","occupied","steepness","filter_type"};
    for(int band=0;band<7;++band)for(int slot=0;slot<4;++slot)for(int bank=0;bank<3;++bank)
        for(int field=0;field<10;++field)
            omnisCarveParameters_[(size_t)((band*4+slot)*3+bank)][(size_t)field]=
                apvts.getRawParameterValue(carveBankId(band,slot,bank,omnisFields[field]));
    constexpr const char* polyFields[]{"gain_db","band_q","comp_offset","dynamics_mode","comp_ratio","detector","limit_amount","mono","solo","decay","limit_on","on"};
    for(int band=0;band<7;++band)for(int bank=0;bank<4;++bank)
        for(int field=0;field<12;++field)
            polyBandParameters_[(size_t)(band*4+bank)][(size_t)field]=apvts.getRawParameterValue(polyBandBankId(band,bank,polyFields[field]));
    for(int band=0;band<7;++band)for(int slot=0;slot<4;++slot)
        for(int field=0;field<10;++field)
            polyMasterCarveParameters_[(size_t)(band*4+slot)][(size_t)field]=apvts.getRawParameterValue(carveBankId(band,slot,3,omnisFields[field]));
    engineMode = apvts.getRawParameterValue("roots_engine_mode");
    bypassValue = apvts.getRawParameterValue("surgery_bypass");
    trimValue = apvts.getRawParameterValue("surgery_output_db");
    masterDomainValue_ = apvts.getRawParameterValue("master_output_domain");
    weatherModeValue_=apvts.getRawParameterValue("sonar_weather_mode");
    visualStyleValue_=apvts.getRawParameterValue("sonar_visual_style");jukeModeValue_=apvts.getRawParameterValue("juke_mode");
    weatherFillValue_=apvts.getRawParameterValue("aura_color");

    for(auto& peak:matrixPeakDb_)peak.store(-144.f);
    for (auto& v : spectrum)
        v.store(kFloorDb);

    for (int s = 0; s < numSections; ++s)
    {
        stereoActivity[(size_t)s].store(0.0f);
        bandPeakDb_[(size_t)s].store(-144.0f);
        bandDynamics_[(size_t)s][0].store(-144.0f);
        soloParameterIds[(size_t)s] = sectionId(s, "solo");
        apvts.addParameterListener(soloParameterIds[(size_t)s], this);
    }
    for(int band=0;band<numSections;++band)
        bandSoloParameterIds[(size_t)band]=bandTerritorySoloId(band); // stable existing host ID
    for(int node=0;node<14;++node) {
        magneticFrequencyParameterIds[(size_t)node]=bandNodeId(node,"hz");
        apvts.addParameterListener(magneticFrequencyParameterIds[(size_t)node],this);
    }
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal) {
        const std::array<juce::String,4> ids {
            bandTerritoryControlId(bandOrdinal,"present"), bandTerritoryControlId(bandOrdinal,"domain"),
            bandTerritoryControlId(bandOrdinal,"left_link"), bandTerritoryControlId(bandOrdinal,"right_link")
        };
        for(int field=0;field<4;++field) {
            const auto index=(size_t)(bandOrdinal*4+field);
            magneticStateParameterIds[index]=ids[(size_t)field];
            apvts.addParameterListener(magneticStateParameterIds[index],this);
        }
    }
    for(auto& value:magneticReleased_)value.store(-1);
    for(auto& value:magneticFormer_)value.store(-1);
    if(const auto initial=readMagneticBandModel();initial.valid())
        lastValidBandModel_=initial;
    apvts.state.setProperty("magneticFactoryLinks",2,nullptr);
#if defined(SCALPEL_POLY_RESEARCH_BUILD)
    // Allocate at instance construction, never inside the audio callback.
    setPolyMatrixForDiagnostics(true,true);
#endif
}

PRISMVSTAudioProcessor::~PRISMVSTAudioProcessor()
{
    // Reject new asynchronous host reconciliation before unregistering
    // listeners. Cancellation belongs after the last producer is detached.
    scalpel::lifecycle::trace("processor destructor begin",this);
    shuttingDown_.store(true,std::memory_order_release);
    for (const auto& id : soloParameterIds)
        apvts.removeParameterListener(id, this);
    for(const auto& id:magneticFrequencyParameterIds)
        apvts.removeParameterListener(id,this);
    for(const auto& id:magneticStateParameterIds)
        apvts.removeParameterListener(id,this);

    cancelPendingUpdate();
    scalpel::lifecycle::trace("processor listeners detached",this);
    releaseResources();
    cancelPendingUpdate();
    scalpel::lifecycle::trace("processor destructor body complete",this);
}

int PRISMVSTAudioProcessor::getActiveSoloSection() const noexcept
{
    const int recent = latestSoloSection.load();
    if (recent >= 0 && recent < numSections
        && read(apvts, soloParameterIds[(size_t)recent]) >= 0.5f)
        return recent;

    for (int s = 0; s < numSections; ++s)
        if (read(apvts, soloParameterIds[(size_t)s]) >= 0.5f)
            return s;

    return -1;
}

unsigned PRISMVSTAudioProcessor::getBandSoloMask(int logicalDomain) const noexcept
{
    unsigned present=0;
    for(int band=0;band<numSections;++band)
        if(bandTerritoryParameters[(size_t)band].values[16]->load()>=.5f)present|=1u<<band;
    const int domain=logicalDomain<0?getCarveEditDomain():juce::jlimit(0,3,logicalDomain);
    return bandSoloMaskForSnapshot(domain,isPolyMatrixActive(),present);
}

unsigned PRISMVSTAudioProcessor::bandSoloMaskForSnapshot(int domain,bool matrix,unsigned presentMask) const noexcept
{
    unsigned mask=0;
    for(int band=0;band<numSections;++band){
        if((presentMask&(1u<<band))==0)continue;
        const int bank=excalibur::routing::polyStorage(polyBandLegacyDomain_[(size_t)band].load(),domain);
        const auto* solo=matrix?polyBandParameters_[(size_t)(band*4+bank)][8]:
                               bandTerritoryParameters[(size_t)band].values[11];
        if(solo->load()>=.5f)mask|=1u<<band;
    }
    return mask;
}

unsigned PRISMVSTAudioProcessor::getAuditionSoloMask() const noexcept
{
    unsigned present=0;
    for(int band=0;band<numSections;++band)
        if(bandTerritoryParameters[(size_t)band].values[16]->load()>=.5f)present|=1u<<band;
    const auto requested=getBandSoloMask()&present;
    return requested==present?0u:requested;
}
void PRISMVSTAudioProcessor::selectMasterMonitor(int domain)
{
    const auto assign=[&](const juce::String& id,float v){
        if(auto* p=apvts.getParameter(id)){
            const float normalized=p->convertTo0to1(v);
            if(p->getValue()==normalized)return;
            p->beginChangeGesture();p->setValueNotifyingHost(normalized);p->endChangeGesture();
        }
    };
    // MASTER is an independent audition bank. Never clear another
    // bank's SOLO memory merely because its selector lost focus.
    if(!isPolyMatrixActive())
        for(int band=0;band<numSections;++band)assign(bandTerritorySoloId(band),0.f);
    assign("master_output_domain",(float)juce::jlimit(0,2,domain));
}
void PRISMVSTAudioProcessor::parameterChanged(const juce::String& parameterID, float newValue)
{
    if(shuttingDown_.load(std::memory_order_acquire))return;
    for (int s = 0; s < numSections; ++s)
    {
        if (parameterID != soloParameterIds[(size_t)s])
            continue;

        if (newValue >= 0.5f)
            latestSoloSection.store(s);
        else if (latestSoloSection.load() == s)
            latestSoloSection.store(-1);

        // The parameter callback can arrive on the audio thread. Never
        // notify the host or mutate other parameters from here.
        triggerAsyncUpdate();
        return;
    }
    for(const auto& id:magneticFrequencyParameterIds)
        if(parameterID==id){triggerAsyncUpdate();return;}
    for(const auto& id:magneticStateParameterIds)
        if(parameterID==id){triggerAsyncUpdate();return;}
}

void PRISMVSTAudioProcessor::handleAsyncUpdate()
{
    if(shuttingDown_.load(std::memory_order_acquire))return;
    sanitizeMagneticBandState();
    reconcileExclusiveSolo();
}

scalpel::bands::Model PRISMVSTAudioProcessor::readMagneticBandModel() const noexcept
{
    using namespace scalpel::bands;
    Model model;
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal) {
        auto& band=model.bands[(size_t)bandOrdinal];
        band.present=bandTerritoryParameters[(size_t)bandOrdinal].values[16]->load()>=0.5f;
        band.left=scalpel::bands::hostBoundaryHz(nodeParameters[(size_t)(bandOrdinal*2)][0]->load());
        band.right=scalpel::bands::hostBoundaryHz(nodeParameters[(size_t)(bandOrdinal*2+1)][0]->load());
        band.domain=(Domain)juce::jlimit(0,2,juce::roundToInt(
            bandTerritoryParameters[(size_t)bandOrdinal].values[3]->load()));
        for(int anchor=0;anchor<2;++anchor) {
            const auto suffix=anchor==0?"left_link":"right_link";
            const int encoded=juce::roundToInt(read(apvts,bandTerritoryControlId(bandOrdinal,suffix)));
            band.links[(size_t)anchor]=encoded>=0&&encoded<14
                ?Link{encoded/2,encoded%2?Anchor::right:Anchor::left}:Link{};
            const auto node=(size_t)(bandOrdinal*2+anchor);
            band.released[(size_t)anchor]=magneticReleased_[node].load();
            band.former[(size_t)anchor]=magneticFormer_[node].load();
        }
    }
    return model;
}

scalpel::bands::Model PRISMVSTAudioProcessor::magneticBandModel() const noexcept
{
    const auto model=readMagneticBandModel();
    return model.valid()?model:lastValidBandModel_;
}

void PRISMVSTAudioProcessor::setMagneticBandModel(const scalpel::bands::Model& model)
{
    using namespace scalpel::bands;
    if (!model.valid()) return;
    // An odd sequence identifies a multi-parameter editor write. The audio
    // thread can continue processing its previous complete layout during it.
    magneticEditSequence.fetch_add(1);
    const auto assign=[this](const juce::String& id,float value) {
        if(auto* parameter=apvts.getParameter(id)) {
            const float normal=parameter->convertTo0to1(value);
            if(parameter->getValue()!=normal) parameter->setValueNotifyingHost(normal);
        }
    };
    for(int bandOrdinal=0;bandOrdinal<count;++bandOrdinal) {
        const auto& band=model.bands[(size_t)bandOrdinal];
        // Removed slots must retain their own saved geometry/domain, not
        // whichever values happened to be in the destination processor.
        // The presence bit still excludes them from DSP.
        assign(magneticFrequencyParameterIds[(size_t)(bandOrdinal*2)],(float)band.left);
        assign(magneticFrequencyParameterIds[(size_t)(bandOrdinal*2+1)],(float)band.right);
        assign(magneticStateParameterIds[(size_t)(bandOrdinal*4+1)],(float)band.domain);
        if(!band.present){
            assign(bandSoloParameterIds[(size_t)bandOrdinal],0.f);
            for(int bank=1;bank<4;++bank)assign(polyBandBankId(bandOrdinal,bank,"solo"),0.f);
        }
        assign(magneticStateParameterIds[(size_t)(bandOrdinal*4)],band.present?1.f:0.f);
        for(int anchor=0;anchor<2;++anchor){
            const auto connection=band.links[(size_t)anchor];
            const float encoded=connection.band<0?-1.f:
                (float)(connection.band*2+(connection.anchor==Anchor::right));
            assign(magneticStateParameterIds[(size_t)(bandOrdinal*4+2+anchor)],encoded);
            const auto node=(size_t)(bandOrdinal*2+anchor);
            magneticReleased_[node].store(band.released[(size_t)anchor]);
            magneticFormer_[node].store(band.former[(size_t)anchor]);
        }
    }
    magneticEditSequence.fetch_add(1);
    const auto committed=readMagneticBandModel();
    if(committed.valid())lastValidBandModel_=committed;
}

void PRISMVSTAudioProcessor::sanitizeMagneticBandState()
{
    using namespace scalpel::bands;
    if(sanitizingMagneticState_)return;
    auto candidate=readMagneticBandModel();
    // Direct host removal can invalidate reciprocal links. Routing cannot.
    // Release only absent endpoints; preserve every accepted frequency.
    for(int i=0;i<count;++i)for(auto anchor:{Anchor::left,Anchor::right}){
        const auto connection=candidate.link(i,anchor);
        if(connection.band<0||connection.band>=count)continue;
        if(!candidate.bands[(size_t)i].present||!candidate.bands[(size_t)connection.band].present)
            candidate.unlink(i,anchor);
    }
    // A single host frequency edit on a reciprocal pair must move its peer.
    for(int i=0;i<count;++i)for(auto anchor:{Anchor::left,Anchor::right}){
        const auto connection=candidate.link(i,anchor);
        if(connection.band<=i||connection.band>=count)continue;
        const auto reverse=candidate.link(connection.band,connection.anchor);
        if(reverse.band!=i||reverse.anchor!=anchor)continue;
        auto& a=candidate.frequency(i,anchor);
        auto& b=candidate.frequency(connection.band,connection.anchor);
        const double oldA=lastValidBandModel_.frequency(i,anchor);
        const double oldB=lastValidBandModel_.frequency(connection.band,connection.anchor);
        if(a!=b&&oldA==oldB){
            if(a==oldA)a=b;
            else if(b==oldB)b=a;
        }
    }
    // Host routing/presence edits need the same recovery as the UI.
    // Explicit link-only automation is not relinked here.
    if(candidate.valid()){
        bool recovered=candidate.clearSeparatedReleases();
        for(int i=0;i<count;++i){
            const auto& now=candidate.bands[(size_t)i];
            const auto& before=lastValidBandModel_.bands[(size_t)i];
            if(now.present&&(!before.present||now.domain!=before.domain))
                recovered=candidate.relinkTouching(i)||recovered;
        }
        if(recovered||!readMagneticBandModel().valid()){
            setMagneticBandModel(candidate);
            return;
        }
    }
    if(candidate.valid()) {
        lastValidBandModel_=candidate;
        return;
    }

    sanitizingMagneticState_=true;
    const auto assign=[this](const juce::String& id,float value) {
        if(auto* parameter=apvts.getParameter(id))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal) {
        const auto& band=lastValidBandModel_.bands[(size_t)bandOrdinal];
        assign(bandTerritoryControlId(bandOrdinal,"present"),band.present?1.f:0.f);
        assign(bandTerritoryControlId(bandOrdinal,"domain"),(float)band.domain);
        assign(bandNodeId(bandOrdinal*2,"hz"),(float)band.left);
        assign(bandNodeId(bandOrdinal*2+1,"hz"),(float)band.right);
        for(int anchor=0;anchor<2;++anchor) {
            const auto connection=band.links[(size_t)anchor];
            const float encoded=connection.band<0?-1.f:
                (float)(connection.band*2+(connection.anchor==Anchor::right?1:0));
            assign(bandTerritoryControlId(bandOrdinal,anchor==0?"left_link":"right_link"),encoded);
            const auto node=(size_t)(bandOrdinal*2+anchor);
            magneticReleased_[node].store(band.released[(size_t)anchor]);
            magneticFormer_[node].store(band.former[(size_t)anchor]);
        }
    }
    sanitizingMagneticState_=false;
}

void PRISMVSTAudioProcessor::reconcileExclusiveSolo()
{
    const int active = getActiveSoloSection();
    if (active < 0)
        return;

    for (int s = 0; s < numSections; ++s)
        if (s != active && read(apvts, soloParameterIds[(size_t)s]) >= 0.5f)
            if (auto* p = apvts.getParameter(soloParameterIds[(size_t)s]))
                p->setValueNotifyingHost(p->convertTo0to1(0.0f));
}

void PRISMVSTAudioProcessor::resetTrackOwners() noexcept
{
    decay_.reset();
    if(polyDecay_)for(auto& engine:*polyDecay_)engine.reset();
}

void PRISMVSTAudioProcessor::releaseResources()
{
    scalpel::lifecycle::trace("release enter",this);
    const std::lock_guard<std::mutex> lifecycleGuard(lifecycleMutex_);
    scalpel::lifecycle::trace("release lifecycle lock acquired",this);
    // VST3 may release twice. First exclude the active callback, mark this
    // instance inactive and DROP its lock before waiting for the worker.
    bool prepared=false;
    {
        const juce::ScopedLock callbackGuard(getCallbackLock());
        prepared=processingPrepared_;
        processingPrepared_=false;
    }
    scalpel::lifecycle::trace("release callback lock released",this);
    if(!prepared){scalpel::lifecycle::trace("release already inactive",this);return;}
    analyzerWorker.signalThreadShouldExit();
    analyzerEvent.signal();
    scalpel::lifecycle::trace("release analyzer join begin",this);
    analyzerWorker.stopThread(-1); // Clean join, never force-kill the FFT worker.
    scalpel::lifecycle::trace("release analyzer join complete",this);
    resetTrackOwners();
    scalpel::lifecycle::trace("release complete",this);
}

bool PRISMVSTAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void PRISMVSTAudioProcessor::sanitizeCrossovers()
{
    constexpr float minRatio = 1.08f;
    float previous = 20.0f;

    for (int i = 0; i < numCrossovers; ++i)
    {
        const float remaining = (float)(numCrossovers - 1 - i);
        const float maxForIndex = 20000.0f / std::pow(minRatio, remaining + 1.0f);
        const float low = previous * minRatio;
        const float current = read(apvts, crossoverId(i));
        const float corrected = juce::jlimit(low, maxForIndex, current);

        if (auto* p = apvts.getParameter(crossoverId(i)))
            if (std::abs(corrected - current) > 0.001f)
                p->setValueNotifyingHost(p->convertTo0to1(corrected));

        previous = corrected;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout PRISMVSTAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    juce::NormalisableRange<float> crossoverRange(20.0f, 20000.0f, 0.01f);
    crossoverRange.setSkewForCentre(1000.0f);

    for (int i = 0; i < numCrossovers; ++i)
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { crossoverId(i), 1 },
            "Crossover " + juce::String(i + 1),
            crossoverRange, kDefaultCrossovers[(size_t)i]));

    juce::NormalisableRange<float> attackRange(0.10f, 250.0f, 0.01f);
    attackRange.setSkewForCentre(10.0f);
    juce::NormalisableRange<float> releaseRange(5.0f, 2500.0f, 0.1f);
    releaseRange.setSkewForCentre(180.0f);

    for (int i = 0; i < numSections; ++i)
    {
        const auto prefix = juce::String(sectionName(i)) + " ";

        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { sectionId(i, "on"), 1 }, prefix + "On", true));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { sectionId(i, "solo"), 1 }, prefix + "Solo", false));

        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "input_db"), 1 }, prefix + "Input",
            juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "output_db"), 1 }, prefix + "Output",
            juce::NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f));

        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "attack_ms"), 1 }, prefix + "Attack",
            attackRange, 10.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "release_ms"), 1 }, prefix + "Release",
            releaseRange, 180.0f));

        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "width_pct"), 1 }, prefix + "Stereo Width",
            juce::NormalisableRange<float>(0.0f, 200.0f, 0.1f), 100.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "onyx_pct"), 1 }, prefix + "ONYX",
            juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f));

        // The transfer map owns these. They are intentionally not duplicated as knobs.
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "threshold_db"), 1 }, prefix + "Curve Threshold",
            juce::NormalisableRange<float>(-60.0f, 0.0f, 0.01f), -18.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "ratio"), 1 }, prefix + "Curve Ratio",
            juce::NormalisableRange<float>(1.0f, 20.0f, 0.01f), 1.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { sectionId(i, "curve"), 1 }, prefix + "Curve Shape",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), 0.0f));
    }

    // BANDS replaces the visible six-knob interface. Keep legacy parameter
    // IDs for saved Alpha compatibility; the dedicated BANDS path ignores them.
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "roots_engine_mode", 1 }, "BAND Engine", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "roots_mono", 1 }, "BAND Mono", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "scalpel_xray", 1 }, "X-RAY Visualizer", true));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "roots_space", 1 }, "BAND Space",
        juce::NormalisableRange<float>(0.0f,100.0f,0.1f),50.0f));

    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal)
    {
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { bandTerritorySoloId(bandOrdinal), 1 },
            "BAND "+juce::String(bandOrdinal+1)+" SOLO",false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { bandTerritoryGainId(bandOrdinal), 1 },
            juce::String(sectionName(bandOrdinal)) + " Gain",
            juce::NormalisableRange<float>(-60.0f,60.0f,0.01f),0.0f));
        const auto id=[bandOrdinal](const char* suffix){return bandTerritoryControlId(bandOrdinal,suffix);};
        const auto label=juce::String(sectionName(bandOrdinal))+" ";
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{id("on"),1},label+"Enabled",true));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{id("mono"),1},label+"Mono Within Territory",false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("space"),1},label+"Band Space",
            juce::NormalisableRange<float>(0.0f,100.0f,0.1f),50.0f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("threshold"),1},label+"Compression Threshold",
            juce::NormalisableRange<float>(-60.0f,0.0f,0.1f),0.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id("comp"),1},label+"Compression Profile",
            juce::StringArray{"OFF","OPTICAL 3:1","OPTICAL 4:1","CLB1 TUBE 3:1","FAST 4:1"},0));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id("domain"),1},label+"EQ Domain",
            juce::StringArray{"STEREO","MID","SIDE"},0));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id("detector"),1},label+"Compression Domain",
            juce::StringArray{"STEREO LINK","DUAL MID/SIDE","MID ONLY","SIDE ONLY"},0));
    }

    // The v1.0 global ONYX IDs remain registered for session compatibility;
    // they no longer alter the master bus.
    for (int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal)
        for(const auto& fx:std::array<std::pair<const char*,const char*>,4> {{
            {"sparkle","Sparkle"},{"shine","Shine"},{"smooth","Smoothening"},{"tape","Vintage Tape"} }})
            p.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { bandTerritoryControlId(bandOrdinal,juce::String("onyx_")+fx.first), 1 },
                juce::String(sectionName(bandOrdinal))+" ONYX "+fx.second,
                juce::NormalisableRange<float>(0.0f,100.0f,0.1f),0.0f));
    // Newly allocated IDs cannot collide with existing ONYX/CARVE automation.
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
        const auto label=juce::String(sectionName(bandOrdinal))+" ";
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"color_dynamic"),1},label+"COLOR Dynamic",
            juce::NormalisableRange<float>(0.0f,100.0f,0.1f),0.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"phase"),1},
            juce::String("BAND ")+juce::String(bandOrdinal+1)+" PHASE CORRECTION",false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"limit_amount"),1},label+"LIMIT Optical Amount",
            juce::NormalisableRange<float>(0.0f,100.0f,0.1f),0.0f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"limit_on"),1},label+"LIMIT Optical Enabled",false));
    }
    for (const auto& effect : std::array<std::pair<const char*, const char*>,4> {{
        {"surgery_onyx_sparkle","ONYX Sparkle"}, {"surgery_onyx_shine","ONYX Shine"},
        {"surgery_onyx_smooth","ONYX Smoothening"}, {"surgery_onyx_tape","ONYX Vintage Tape"} }})
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { effect.first, 1 }, effect.second,
            juce::NormalisableRange<float>(0.0f,100.0f,0.1f),0.0f));
    // Deprecated per-handle effect IDs are retained for old presets, but ignored
    // by the BANDS engine. Only the two Hz handles remain active.
    for (int i=0;i<prism::bands::v2::kNodes;++i)
    {
        using namespace prism::bands::v2;
        const auto id=[i](const char* suffix){return bandNodeId(i,suffix);};
        const juce::String name="BAND BOUNDARY " + juce::String(i+1) + " ";
        juce::NormalisableRange<float> hzRange(20.0f,20000.0f,0.01f);
        hzRange.setSkewForCentre(1000.0f);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("hz"),1}, name + "Hz",hzRange,(float)Engine::defaults[(size_t)i]));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("gain_db"),1}, name + "Gain",
            juce::NormalisableRange<float>(-60.0f,60.0f,0.01f),0.0f));
        juce::NormalisableRange<float> qRange(0.15f,24.0f,0.01f);
        qRange.setSkewForCentre(1.0f);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("q"),1}, name + "Q",qRange,1.5f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{id("on"),1},name + "On",true));
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{id("solo"),1},name + "Solo",false));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id("domain"),1},name + "EQ Domain",
            juce::StringArray{"STEREO","MID","SIDE"},0));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("space"),1},name + "Band Space",
            juce::NormalisableRange<float>(0.0f,100.0f,0.1f),50.0f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id("comp"),1},name + "Compressor",
            juce::StringArray{"OFF","OPTICAL 3:1","OPTICAL 4:1","CLB1 TUBE 3:1","FAST 4:1"},0));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id("detector"),1},name + "Dynamics Domain",
            juce::StringArray{"STEREO LINK","DUAL MID/SIDE","MID ONLY","SIDE ONLY"},0));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id("threshold"),1},name + "Threshold",
            juce::NormalisableRange<float>(-60.0f,0.0f,0.1f),-18.0f));
    }

    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "analyzer_depth", 2 }, "Analyzer Depth",
        juce::StringArray { "FULL -96", "DEEP -120", "FORENSIC -144" }, 0));

    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "analyzer_slope", 2 }, "Analyzer Display Slope",
        juce::NormalisableRange<float>(0.0f, 6.0f, 0.1f), 0.0f));

    juce::NormalisableRange<float> auraMemoryRange(0.0f, 10.0f, 0.01f);
    auraMemoryRange.setSkewForCentre(0.4f);
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { "aura_memory", 2 }, "Spectrum Release Time",
        auraMemoryRange, 0.18f));

    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "aura_color", 1 }, "Measured Spectral Energy Fill", false));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "surgery_heat_view", 1 }, "Legacy Spectrum View (Retired)", false));

    // Four original surgically controllable EQ nodes in each of seven BANDS.
    for(int bandOrdinal=0;bandOrdinal<surgery::kBandTerritories;++bandOrdinal)
        for(int slot=0;slot<surgery::kSlots;++slot) {
            const auto id=[bandOrdinal,slot](const char* s){return carveId(bandOrdinal,slot,s);};
            const auto name=juce::String("CARVE ")+juce::String(bandOrdinal+1)+"/"+juce::String(slot+1)+" ";
            p.push_back(std::make_unique<juce::AudioParameterBool>(
                juce::ParameterID{id("on"),1},name+"Enabled",false));
            juce::NormalisableRange<float> range(20.0f,20000.0f,0.01f);
            range.setSkewForCentre(1000.0f);
            p.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{id("hz"),1},name+"Frequency",range,
                surgery::defaultCarveHz(bandOrdinal,slot)));
            p.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{id("depth"),1},name+"Cut Depth",
                juce::NormalisableRange<float>(0.0f,36.0f,0.01f),0.0f));
            juce::NormalisableRange<float> q(0.3f,96.0f,0.001f);q.setSkewForCentre(4.0f);
            p.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{id("q"),1},name+"Q",q,surgery::precision::defaultCarveQ));
            p.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{id("threshold"),1},name+"Threshold",
                juce::NormalisableRange<float>(-60.0f,0.0f,0.1f),-24.0f));
            p.push_back(std::make_unique<juce::AudioParameterBool>(
                juce::ParameterID{id("dynamic"),1},name+"Dynamic",false));
            p.push_back(std::make_unique<juce::AudioParameterChoice>(
                juce::ParameterID{id("domain"),1},name+"Channel",
                juce::StringArray{"STEREO","MID","SIDE"},0));
        }
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"surgery_theme",1},"Surgery UI Theme",
        juce::StringArray{"ONYX","ETHER LAB","ALIEN GRID","CINEMA VOID"},0));
    // Canonical SCALPEL seven-band identity: red, orange, green, cyan,
    // dark blue, amethyst purple, pink.
    static constexpr unsigned colours[]{
        0xE05246,0xD99045,0x6EAA78,0x55BFCB,0x425D9B,0x9A63B8,0xD97A9C
    };
    for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)
        p.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{"surgery_root"+juce::String(bandOrdinal+1)+"_rgb",1},
            "BAND "+juce::String(bandOrdinal+1)+" Colour",0,16777215,(int)colours[bandOrdinal]));
    // Append new IDs so every historical parameter and its ordering stays intact.
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "surgery_bypass", 1 }, "Surgery Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "surgery_output_db", 1 }, "Surgery Output Trim",
        juce::NormalisableRange<float>(-24.0f, 12.0f, 0.01f), 0.0f));
    // Optional visual-only append: historical IDs, ordering and defaults stay intact.
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"sonar_weather_mode",1},"SONAR Visual Mode",juce::StringArray{"STANDARD","STORM SYMBIOTE"},0));
    p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"sonar_reduced_motion",1},"SONAR Reduced Motion",true));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"sonar_visual_style",1},"SONAR Visual Style",juce::StringArray{"Standard","Storm Symbiote","Synesthesia","Brooding","Pulse","Aura","Focus","Standard+"},0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"juke_mode",1},"JUKE Mode",juce::StringArray{"Real Jukebox","Storm Tube","Symbiote Flow","Pulse Rail","Ambient Idle","Off"},0));
    // Magnetic lifecycle state is appended after all historical IDs. Every
    // factory band remains present, matching the approved seven-band graph.
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
        const auto label=juce::String("BAND ")+juce::String(bandOrdinal+1)+" ";
        p.push_back(std::make_unique<BandPresenceParameter>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"present"),1},
            label+"Present",true));
        p.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"left_link"),1},
            label+"Left Magnetic Link",-1,13,scalpel::bands::Model::factoryLinkCode(bandOrdinal,scalpel::bands::Anchor::left)));
        p.push_back(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"right_link"),1},
            label+"Right Magnetic Link",-1,13,scalpel::bands::Model::factoryLinkCode(bandOrdinal,scalpel::bands::Anchor::right)));
    }
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
        const auto label="BAND "+juce::String(bandOrdinal+1)+" ";
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"dynamics_mode"),1},
            label+"Dynamics Mode",juce::StringArray{"Disabled","Off","176E","CE1B"},1));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"comp_offset"),1},label+"Comp Calibration",
            juce::NormalisableRange<float>(-9.0f,9.0f,0.1f),0.0f));
        for(int slot=0;slot<4;++slot)
            p.push_back(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{carveId(bandOrdinal,slot,"gain_db"),1},
                "CARVE "+juce::String(bandOrdinal+1)+"/"+juce::String(slot+1)+" Gain",
                juce::NormalisableRange<float>(-40.0f,40.0f,0.01f),0.0f));
    }
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"master_output_domain",1},"Master Output Domain",
        juce::StringArray{"Stereo","Mid","Side"},0));
    for (int bandOrdinal=0; bandOrdinal<numSections; ++bandOrdinal)
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"comp_ratio"),1},
            "BAND "+juce::String(bandOrdinal+1)+" Compressor Ratio",
            juce::StringArray{"AUTO","2:1","3:1","4:1","6:1","8:1","12:1","20:1"},0));
    // Append only: retain every historical host parameter ID and index.
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal)
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{bandMuteId(bandOrdinal),1},
            "BAND "+juce::String(bandOrdinal+1)+" Mute",false));
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal)
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{bandTerritoryControlId(bandOrdinal,"band_q"),1},
            "BAND "+juce::String(bandOrdinal+1)+" Relative Q",
            juce::NormalisableRange<float>(0.5f,4.0f,0.01f),1.0f));
    // Appended visual-only parameter; preserve every previous ID and index.
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"black_blood_optics",1},"BLACK BLOOD Optical Mode",
        juce::StringArray{"ONYX","FUSION","HEATMAP","BASIC"},scalpel::visualdefaults::factoryOpticalMode));
    p.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"black_blood_enabled",1},"BLACK BLOOD Material",false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"analyze_trace_morph",1},"TRACE MORPH",
        juce::NormalisableRange<float>(0.f,100.f,1.f),0.f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"analyze_display_range",1},"DISPLAY RANGE",
        juce::NormalisableRange<float>(24.f,144.f,1.f),60.f));
    // Visual-only append. Existing choice ordinals and parameter indices remain unchanged.
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{"analyze_custom_rgb",1},"CUSTOM Colour",0,16777215,int(scalpel::visualdefaults::factoryCustomRgb)));
    p.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"orca_resonance",1},"RESONANCE (Visual)",
        juce::NormalisableRange<float>(0.f,100.f,1.f),0.f));
    // Append independent TRACK automation; never reinterpret legacy PHASE.
    for(int i=0;i<numSections;++i)
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{bandTerritoryControlId(i,"track"),1},
            juce::String("BAND ")+juce::String(i+1)+" TRACK",false));
    // TRACK remains stored but is not reinterpreted as DECAY.
    for(int i=0;i<numSections;++i)
        p.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{bandTerritoryControlId(i,"decay"),1},
            juce::String("BAND ")+juce::String(i+1)+" DECAY",false));
    // Append two physical records per legacy CARVE; leave old IDs/order intact.
    for(int band=0;band<7;++band)for(int slot=0;slot<4;++slot)for(int bank=0;bank<3;++bank){
        const auto id=[&](const char* field){return carveBankId(band,slot,bank,field);};
        const auto name=juce::String("CARVE ")+juce::String(band+1)+"/"+juce::String(slot+1)+" Bank "+juce::String(bank+1)+" ";
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id("occupied"),1},name+"Occupied",false));
        if(bank==0)continue;
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id("on"),1},name+"Enabled",false));
        juce::NormalisableRange<float> hz(20.f,20000.f,.01f);hz.setSkewForCentre(1000.f);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id("hz"),1},name+"Frequency",hz,surgery::defaultCarveHz(band,slot)));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id("depth"),1},name+"Depth",juce::NormalisableRange<float>(0.f,36.f,.01f),0.f));
        juce::NormalisableRange<float> q(.3f,96.f,.001f);q.setSkewForCentre(4.f);
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id("q"),1},name+"Q",q,surgery::precision::defaultCarveQ));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id("threshold"),1},name+"Threshold",juce::NormalisableRange<float>(-60.f,0.f,.1f),-24.f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id("dynamic"),1},name+"Dynamic",false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id("gain_db"),1},name+"Gain",juce::NormalisableRange<float>(-40.f,40.f,.01f),0.f));
    }
    // Append-only profile automation: every physical record defaults to the legacy bell.
    for(int band=0;band<7;++band)for(int slot=0;slot<4;++slot)for(int bank=0;bank<3;++bank)
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{carveBankId(band,slot,bank,"steepness"),1},
            juce::String("CARVE ")+juce::String(band+1)+"/"+juce::String(slot+1)+" Bank "+juce::String(bank+1)+" Steepness",
            juce::StringArray{"CLASSIC","PRECISE","STEEP","SURGICAL"},0));
    juce::StringArray filterTypes;
    for(const auto* name:excalibur::precision::typeNames)filterTypes.add(name);
    for(int band=0;band<7;++band)for(int slot=0;slot<4;++slot)for(int bank=0;bank<3;++bank)
        p.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{carveBankId(band,slot,bank,"filter_type"),1},
            juce::String("CARVE ")+juce::String(band+1)+"/"+juce::String(slot+1)+" Bank "+juce::String(bank+1)+" Type",filterTypes,0));
    // R13.1: append-only storage. Existing physical bank zero remains the
    // legacy host ID; new banks are neutral and are not yet consumed by DSP.
    for(int band=0;band<numSections;++band)for(int bank=1;bank<4;++bank){
        const auto id=[&](const char* field){return juce::ParameterID{polyBandBankId(band,bank,field),1};};
        const auto name="BAND "+juce::String(band+1)+" Poly Bank "+juce::String(bank)+" ";
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("gain_db"),name+"Gain",juce::NormalisableRange<float>(-60.f,60.f,.01f),0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("band_q"),name+"Relative Q",juce::NormalisableRange<float>(.5f,4.f,.01f),1.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("comp_offset"),name+"Comp Calibration",juce::NormalisableRange<float>(-9.f,9.f,.1f),0.f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(id("dynamics_mode"),name+"Dynamics Mode",juce::StringArray{"Disabled","Off","176E","CE1B"},1));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(id("comp_ratio"),name+"Compressor Ratio",juce::StringArray{"AUTO","2:1","3:1","4:1","6:1","8:1","12:1","20:1"},0));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(id("detector"),name+"Compression Domain",juce::StringArray{"STEREO LINK","DUAL MID/SIDE","MID ONLY","SIDE ONLY"},0));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("limit_amount"),name+"LIMIT Optical Amount",juce::NormalisableRange<float>(0.f,100.f,.1f),0.f));
    }
    for(int band=0;band<numSections;++band)for(int slot=0;slot<4;++slot){
        const auto id=[&](const char* field){return juce::ParameterID{carveBankId(band,slot,3,field),1};};
        const auto name="CARVE "+juce::String(band+1)+"/"+juce::String(slot+1)+" MASTER ";
        juce::NormalisableRange<float> hz(20.f,20000.f,.01f);hz.setSkewForCentre(1000.f);
        juce::NormalisableRange<float> q(.3f,96.f,.001f);q.setSkewForCentre(4.f);
        p.push_back(std::make_unique<juce::AudioParameterBool>(id("occupied"),name+"Occupied",false));
        p.push_back(std::make_unique<juce::AudioParameterBool>(id("on"),name+"Enabled",false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("hz"),name+"Frequency",hz,surgery::defaultCarveHz(band,slot)));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("depth"),name+"Depth",juce::NormalisableRange<float>(0.f,36.f,.01f),0.f));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("q"),name+"Q",q,surgery::precision::defaultCarveQ));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("threshold"),name+"Threshold",juce::NormalisableRange<float>(-60.f,0.f,.1f),-24.f));
        p.push_back(std::make_unique<juce::AudioParameterBool>(id("dynamic"),name+"Dynamic",false));
        p.push_back(std::make_unique<juce::AudioParameterFloat>(id("gain_db"),name+"Gain",juce::NormalisableRange<float>(-40.f,40.f,.01f),0.f));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(id("steepness"),name+"Steepness",juce::StringArray{"CLASSIC","PRECISE","STEEP","SURGICAL"},0));
        p.push_back(std::make_unique<juce::AudioParameterChoice>(id("filter_type"),name+"Type",filterTypes,0));
    }
    // Append only: do not shift any previously registered parameter.
    for(int band=0;band<numSections;++band)for(int bank=1;bank<4;++bank){
        const auto prefix="BAND "+juce::String(band+1)+" Poly Bank "+juce::String(bank)+" ";
        for(const auto* field:{"mono","solo","decay","limit_on","on"})
            p.push_back(std::make_unique<juce::AudioParameterBool>(
                juce::ParameterID{polyBandBankId(band,bank,field),1},prefix+field,
                juce::String(field)=="on"));
    }
    return { p.begin(), p.end() };
}

void PRISMVSTAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    // No lookahead or intentional buffering latency in PRISM.
    setLatencySamples(0);

    // Quiesce the audio state under the host callback lock, then let audio
    // pass through while old worker resources are joined/rebuilt. Do not
    // hold the callback lock across a background thread join.
    const std::lock_guard<std::mutex> lifecycleGuard(lifecycleMutex_);
    if(shuttingDown_.load(std::memory_order_acquire))return;
    {const juce::ScopedLock callbackGuard(getCallbackLock());processingPrepared_=false;}
    analyzerWorker.signalThreadShouldExit();
    analyzerEvent.signal();
    analyzerWorker.stopThread(-1); // Indefinite clean join: never force-kill the FFT worker.
    resetTrackOwners();

    currentSampleRate = sampleRate;
    dryScratch.setSize(2, juce::jmax(1, samplesPerBlock));
    outputTrimSmoother.reset(sampleRate, 0.02);
    masterMidGain_.reset(sampleRate,0.008);
    masterSideGain_.reset(sampleRate,0.008);
    const int masterDomain=getOutputMonitorDomain();
    masterMidGain_.setCurrentAndTargetValue(masterDomain==2?0.f:1.f);
    masterSideGain_.setCurrentAndTargetValue(masterDomain==1?0.f:1.f);
    outputTrimSmoother.setCurrentAndTargetValue(toGain(trimValue->load()));
    bypassMix.reset(sampleRate, 0.005);
    bypassMix.setCurrentAndTargetValue(bypassValue->load() >= 0.5f ? 1.0f : 0.0f);
    wetAsleep_=bypassMix.getCurrentValue()>=1.f;warmupRemaining_=0;previousAnalyzerSource_=-1;
    inputPeakDb.store(kFloorDb); peakDb.store(kFloorDb); gainReductionDb.store(0);
    loudLivePublication_.reset();
    loudIntegratedPublication_.reset();
    bandTerritoryMeters[0].store(1); bandTerritoryMeters[1].store(0); bandTerritoryMeters[2].store(0); bandTerritoryMeters[3].store(1); bandTerritoryMeters[4].store(0);
    for(auto& peak:bandPeakDb_)peak.store(-144.f);
    for(auto& peak:matrixPeakDb_)peak.store(-144.f);
    for(auto& value:bandAppliedCompDb_)value.store(0.f);
    for(auto& band:bandDynamics_){
        band[0].store(-144.f);band[1].store(0.f);band[2].store(0.f);
    }
    bandTerritoriesEngine.prepare(sampleRate);
    if(polyMatrix_)polyMatrix_->prepare(sampleRate);
    // Fixed-storage DECAY; no detection worker is required.
    decay_.prepare(sampleRate);
    if(polyDecay_)for(auto& engine:*polyDecay_)engine.prepare(sampleRate);
    carveEngine.prepare(sampleRate);
    signedCarveEngine.prepare(sampleRate);
    localShapeEngine_.prepare(sampleRate);
    sanitizeCrossovers();

    for (auto& section : sectionStates)
    {
        section.envelope = 0.0f;
        section.gainReductionDb = 0.0f;
    }
    for (auto& v : stereoActivity)
        v.store(0.0f);

    for (int i = 0; i < numCrossovers; ++i)
    {
        const float f = read(apvts, crossoverId(i));
        crossoverSmoothers[(size_t)i].reset(sampleRate, 0.05);
        crossoverSmoothers[(size_t)i].setCurrentAndTargetValue(f);

        for (int c = 0; c < 2; ++c)
        {
            splitters[(size_t)i][(size_t)c].reset();
            splitters[(size_t)i][(size_t)c].setCutoff(sampleRate, f);
        }

        for (int j = 0; j < numSections; ++j)
            for (int c = 0; c < 2; ++c)
            {
                compensators[(size_t)i][(size_t)j][(size_t)c].reset();
                compensators[(size_t)i][(size_t)j][(size_t)c].setCutoff(sampleRate, f);
            }
    }

    loudWeighting_.prepare(sampleRate);
    loudWindows_.prepare(sampleRate);

    analyzerTransport_.reset();
    analyzerHealth_.reset();
    fftWritePos = 0;
    analyzerContinuity_.reset();
    analyzerRoutingWindow_.reset();
    analyzerLayoutRevision_=1;
    analyzerLayoutPublished_=false;
    analyzerLayoutPublication_.reset();
    analyzerEpoch_.fetch_add(1,std::memory_order_acq_rel);
    analyzerChunkSoloMixed_=false;
    fftFifo.fill(0.0f);fftRightFifo.fill(0.0f);leftSpectralPower.fill(0.0f);
    fftData.fill(0.0f);
    labAnalyzer.reset();
    lastAnalyzerDomain_=analyzerDomain_.load();
    {
        const std::lock_guard<std::mutex> lock(analyzerPublicationMutex_);
        for (auto& v : spectrum) v.store(kFloorDb);
        for (auto& v : labDb) v.store(prism::analysis::LabBands::floorDb);
        for (auto& v : labPeakDb) v.store(prism::analysis::LabBands::floorDb);
        measuredAnalyzerDomain_.store(lastAnalyzerDomain_);
        publishedAnalyzerFirst_=0;
        publishedAnalyzerValid_=false;
        publishedAnalyzerContext_={};
    }
    prepareWeatherAnalysis();

    loudEnergyQueue_.reset();
    loudIntegratedHistory_.prepare(864000); // 24 hours at 10 windows/sec
    loudLastPublished_=0;loudLastPublishMs_=0.;
    analyzerWorker.startThread();
    {const juce::ScopedLock callbackGuard(getCallbackLock());processingPrepared_=true;}
}

void PRISMVSTAudioProcessor::updateCrossoverCoefficients(int blockSamples)
{
    for (int i = 0; i < numCrossovers; ++i)
    {
        auto& smoother = crossoverSmoothers[(size_t)i];
        smoother.setTargetValue(read(apvts, crossoverId(i)));
        const float f = smoother.skip(blockSamples);

        for (int c = 0; c < 2; ++c)
            splitters[(size_t)i][(size_t)c].setCutoff(currentSampleRate, f);

        for (int j = 0; j < i; ++j)
            for (int c = 0; c < 2; ++c)
                compensators[(size_t)i][(size_t)j][(size_t)c].setCutoff(currentSampleRate, f);
    }
}

void PRISMVSTAudioProcessor::processSevenSectionEngine(juce::AudioBuffer<float>& buffer)
{
    const int n = buffer.getNumSamples();
    updateCrossoverCoefficients(n);

    std::array<bool, numSections> on {};
    // SOLO is exclusive: the most recently activated section wins.
    // Any stale overlapping host automation is audibly resolved immediately,
    // then reconciled to one true SOLO parameter on the message thread.
    const int activeSolo = getActiveSoloSection();

    std::array<float, numSections> inputGain {}, outputGain {}, attackCoeff {}, releaseCoeff {};
    std::array<float, numSections> width {}, threshold {}, ratio {}, curve {};

    const float sr = (float)currentSampleRate;

    for (int s = 0; s < numSections; ++s)
    {
        on[(size_t)s] = read(apvts, sectionId(s, "on")) >= 0.5f;
        inputGain[(size_t)s] = toGain(read(apvts, sectionId(s, "input_db")));
        outputGain[(size_t)s] = toGain(read(apvts, sectionId(s, "output_db")));

        const float attackMs = juce::jmax(0.10f, read(apvts, sectionId(s, "attack_ms")));
        const float releaseMs = juce::jmax(5.0f, read(apvts, sectionId(s, "release_ms")));
        attackCoeff[(size_t)s] = std::exp(-1.0f / (0.001f * attackMs * sr));
        releaseCoeff[(size_t)s] = std::exp(-1.0f / (0.001f * releaseMs * sr));

        // Preserve the v1.1.1 parameter ID/range for project recall.
        // 100% stored = neutral; 150% stored = maximum +50% widening.
        // Old values outside that territory never narrow or over-expand.
        width[(size_t)s] = juce::jlimit(1.0f, 1.5f,
            read(apvts, sectionId(s, "width_pct")) * 0.01f);
        threshold[(size_t)s] = read(apvts, sectionId(s, "threshold_db"));
        ratio[(size_t)s] = juce::jlimit(1.0f, 20.0f, read(apvts, sectionId(s, "ratio")));
        curve[(size_t)s] = juce::jlimit(-1.0f, 1.0f, read(apvts, sectionId(s, "curve")));
    }

    float maxReduction = 0.0f;
    std::array<double, numSections> midEnergy {};
    std::array<double, numSections> sideEnergy {};
    float* left = buffer.getWritePointer(0);
    float* right = buffer.getWritePointer(1);

    for (int i = 0; i < n; ++i)
    {
        std::array<float, numSections> l {};
        std::array<float, numSections> r {};

        float remL = left[i];
        float remR = right[i];

        for (int x = 0; x < numCrossovers; ++x)
        {
            // Phase-compensate already extracted lower sections for this later split.
            for (int lower = 0; lower < x; ++lower)
            {
                l[(size_t)lower] = compensators[(size_t)x][(size_t)lower][0].process(l[(size_t)lower]);
                r[(size_t)lower] = compensators[(size_t)x][(size_t)lower][1].process(r[(size_t)lower]);
            }

            float lowL = 0.0f, highL = 0.0f;
            float lowR = 0.0f, highR = 0.0f;
            splitters[(size_t)x][0].process(remL, lowL, highL);
            splitters[(size_t)x][1].process(remR, lowR, highR);

            l[(size_t)x] = lowL;
            r[(size_t)x] = lowR;
            remL = highL;
            remR = highR;
        }

        l[(size_t)(numSections - 1)] = remL;
        r[(size_t)(numSections - 1)] = remR;

        float outL = 0.0f;
        float outR = 0.0f;

        for (int s = 0; s < numSections; ++s)
        {
            const bool audible = on[(size_t)s] && (activeSolo < 0 || s == activeSolo);
            if (!audible)
                continue;

            float xL = l[(size_t)s] * inputGain[(size_t)s];
            float xR = r[(size_t)s] * inputGain[(size_t)s];

            auto& state = sectionStates[(size_t)s];
            const float detected = juce::jmax(std::abs(xL), std::abs(xR));
            const float envCoeff = detected > state.envelope
                ? attackCoeff[(size_t)s] : releaseCoeff[(size_t)s];
            state.envelope = envCoeff * state.envelope + (1.0f - envCoeff) * detected;

            const float levelDb = toDb(state.envelope + 1.0e-9f);
            const float overDb = juce::jmax(0.0f, levelDb - threshold[(size_t)s]);
            const float exponent = juce::jmap(curve[(size_t)s], -1.0f, 1.0f, 0.65f, 1.75f);
            const float shapedOver = overDb > 0.0f
                ? 24.0f * std::pow(overDb / 24.0f, exponent)
                : 0.0f;
            state.gainReductionDb = shapedOver * (1.0f - 1.0f / ratio[(size_t)s]);
            maxReduction = juce::jmax(maxReduction, state.gainReductionDb);

            const float dynamicGain = toGain(-state.gainReductionDb);
            xL *= dynamicGain;
            xR *= dynamicGain;

            const float mid = 0.5f * (xL + xR);
            const float side = 0.5f * (xL - xR) * width[(size_t)s];
            xL = (mid + side) * outputGain[(size_t)s];
            xR = (mid - side) * outputGain[(size_t)s];

            // Meter actual processed stereo activity, not knob position.
            // This feeds only the screen; never feeds any DSP decision.
            const double outMid = 0.5 * ((double)xL + (double)xR);
            const double outSide = 0.5 * ((double)xL - (double)xR);
            midEnergy[(size_t)s] += outMid * outMid;
            sideEnergy[(size_t)s] += outSide * outSide;

            outL += xL;
            outR += xR;
        }

        left[i] = outL;
        right[i] = outR;
    }

    gainReductionDb.store(maxReduction);
    for (int s = 0; s < numSections; ++s)
    {
        const double m = midEnergy[(size_t)s];
        const double side = sideEnergy[(size_t)s];
        const float measured = (float)std::sqrt(side / (side + m + 1.0e-15));
        const float previous = stereoActivity[(size_t)s].load();
        stereoActivity[(size_t)s].store(0.72f * previous + 0.28f * measured);
    }
}

void PRISMVSTAudioProcessor::pushAnalyzerSamples(const juce::AudioBuffer<float>& buffer, scalpel::analysis::RoutingContext context)
{
    const int requested = buffer.getNumSamples();
    if(requested<=0)return;
    const int written=analyzerTransport_.push(buffer.getReadPointer(0),buffer.getReadPointer(1),requested,context);
    analyzerHealth_.recordAudioBlock(requested, written);
    if (written > 0)
        analyzerEvent.signal();
}

void PRISMVSTAudioProcessor::runAnalyzerThread()
{
    while (!analyzerWorker.threadShouldExit())
    {
        analyzerEvent.wait(10);
        if (analyzerWorker.threadShouldExit())
            break;
        updateIntegratedOnWorker();
        for (;;)
        {
            if(!analyzerTransport_.consume([this](float left,float right,std::uint64_t position,scalpel::analysis::RoutingContext context){
                consumeAnalyzerSample(left,right,position,context);
            }))break;
            updateIntegratedOnWorker();
            if (analyzerWorker.threadShouldExit())
                break;
        }
    }
    // Lifecycle joins the worker with the audio producer quiescent. Include
    // all remaining complete energy windows, not a partial trailing window.
    updateIntegratedOnWorker(true);
}

void PRISMVSTAudioProcessor::updateIntegratedOnWorker(bool final) noexcept
{
    if(loudEnergyQueue_.failed()){
        loudIntegratedPublication_.publish(scalpel::loudness::floorDb,false,
            static_cast<std::uint32_t>(loudIntegratedHistory_.count()));
        return;
    }
    double energy=0.;
    for(int i=0;i<1024&&loudEnergyQueue_.pop(energy);++i){
        if(!loudIntegratedHistory_.append(energy)){
            loudEnergyQueue_.invalidate();
            loudIntegratedPublication_.publish(scalpel::loudness::floorDb,false,
                static_cast<std::uint32_t>(loudIntegratedHistory_.count()));
            return;
        }
    }
    const auto count=loudIntegratedHistory_.count();
    const double now=juce::Time::getMillisecondCounterHiRes();
    // Publish the first result promptly; subsequent full history scans are
    // rate-limited by wall clock, including the final partial second.
    if(count==loudLastPublished_||(!final&&loudLastPublished_!=0&&now-loudLastPublishMs_<1000.))return;
    const auto result=loudIntegratedHistory_.reading();
    loudLastPublished_=count;loudLastPublishMs_=now;
    loudIntegratedPublication_.publish(result.lufs,result.valid&&!loudEnergyQueue_.failed(),
        static_cast<std::uint32_t>(count));
}

void PRISMVSTAudioProcessor::consumeAnalyzerSample(float left, float right, std::uint64_t position, scalpel::analysis::RoutingContext context)
{
    const auto event=analyzerContinuity_.accept(position);
    analyzerRoutingWindow_.accept(context,event.gap);
    if(event.gap){
        fftWritePos=0;
        labAnalyzer.reset();
        weatherWasEnabled_=false;
    }
    fftFifo[(size_t)fftWritePos] = left;
    fftRightFifo[(size_t)fftWritePos] = right;
    fftWritePos = (fftWritePos + 1) % fftSize;
    if(event.ready && analyzerContinuity_.current(analyzerTransport_.lossEnd()))
        renderSpectrumFrame();
}

void PRISMVSTAudioProcessor::renderSpectrumFrame()
{
    // The mathematical projection is captured with the newest sample.
    // Mixed/unknown routing remains explicitly distinguishable from it.
    const auto routing=analyzerRoutingWindow_.latest();
    const int domain=routing.projection();
    if(domain!=lastAnalyzerDomain_){
        labAnalyzer.reset();
        lastAnalyzerDomain_=domain;
    }
    for (int i = 0; i < fftSize; ++i){
        const size_t source=(size_t)((fftWritePos+i)%fftSize);
        const float left=fftFifo[source],right=fftRightFifo[source];
        fftData[(size_t)i]=domain==1?(left+right)*0.5f:domain==2?(left-right)*0.5f:left;
    }
    std::fill(fftData.begin()+fftSize,fftData.end(),0.0f);
    fftWindow.multiplyWithWindowingTable(fftData.data(),fftSize);
    fft.performFrequencyOnlyForwardTransform(fftData.data());
    if(domain==0){
        for(int bin=0;bin<=fftSize/2;++bin)
            leftSpectralPower[(size_t)bin]=fftData[(size_t)bin]*fftData[(size_t)bin];
        for(int i=0;i<fftSize;++i)
            fftData[(size_t)i]=fftRightFifo[(size_t)((fftWritePos+i)%fftSize)];
        std::fill(fftData.begin()+fftSize,fftData.end(),0.0f);
        fftWindow.multiplyWithWindowingTable(fftData.data(),fftSize);
        fft.performFrequencyOnlyForwardTransform(fftData.data());
        // Stereo power averaging preserves mono level and anti-phase tones.
        for(int bin=0;bin<=fftSize/2;++bin)
            fftData[(size_t)bin]=std::sqrt(0.5f*(leftSpectralPower[(size_t)bin]+
                fftData[(size_t)bin]*fftData[(size_t)bin]));
    }

    // PRISM Analysis 256-bar field, Hann-coherent-gain calibrated.
    // Kept exclusively on the analyzer worker; no audio DSP interaction.
    labAnalyzer.processMagnitudes(fftData.data(), fftSize / 2 + 1,
                                  fftSize, currentSampleRate, (double)fftSize);
    const auto& labFrame = labAnalyzer.frame();
    std::array<float, spectrumBins> nextSpectrum{};
    const int maxBin = fftSize / 2;
    const double sr = juce::jmax(1.0, currentSampleRate);

    for (int i = 0; i < spectrumBins; ++i)
    {
        const float centrePos = (float)i / (float)(spectrumBins - 1);
        const float loPos = juce::jlimit(0.0f, 1.0f, ((float)i - 0.5f) / (float)(spectrumBins - 1));
        const float hiPos = juce::jlimit(0.0f, 1.0f, ((float)i + 0.5f) / (float)(spectrumBins - 1));

        const float centreHz = 20.0f * std::pow(1000.0f, centrePos);
        const float loHz = 20.0f * std::pow(1000.0f, loPos);
        const float hiHz = 20.0f * std::pow(1000.0f, hiPos);

        const int loBin = juce::jlimit(1, maxBin, (int)std::floor(loHz * (double)fftSize / sr));
        const int hiBin = juce::jlimit(loBin, maxBin, (int)std::ceil(hiHz * (double)fftSize / sr));

        float peakMagnitude = 0.0f;
        for (int bin = loBin; bin <= hiBin; ++bin)
            peakMagnitude = juce::jmax(peakMagnitude, (2.0f * fftData[(size_t)bin]) / (float)fftSize);

        if (peakMagnitude <= 0.0f)
        {
            const int nearest = juce::jlimit(1, maxBin,
                juce::roundToInt(centreHz * (float)fftSize / (float)sr));
            peakMagnitude = (2.0f * fftData[(size_t)nearest]) / (float)fftSize;
        }

        nextSpectrum[(size_t)i]=toDb(peakMagnitude + 1.0e-12f);
    }
    // Visual-only feature sidecar, evaluated only while a REACTIVE editor is present.
    scalpel::visualfeatures::Frame visualFeatures;
    const auto* visualMode=apvts.getRawParameterValue("black_blood_optics");
    const auto* cloudMode=apvts.getRawParameterValue("black_blood_enabled");
    if(weatherConsumers_.load(std::memory_order_relaxed)>0&&visualMode&&cloudMode&&weatherFillValue_
       &&visualMode->load(std::memory_order_relaxed)==1.f
       &&cloudMode->load(std::memory_order_relaxed)<.5f&&weatherFillValue_->load(std::memory_order_relaxed)<.5f
       &&analyzerRoutingWindow_.validity()==scalpel::analysis::RoutingValidity::settled){
        visualFeatures=scalpel::visualfeatures::measure(fftData.data(),fftSize/2+1,fftSize,currentSampleRate,weatherWindowSum_,weatherWindowEnergy_);
        if(visualFeatures.valid){
            double peak=0.,sum=0.;
            for(int i=0;i<fftSize;++i){
                const double l=fftFifo[(size_t)i],r=fftRightFifo[(size_t)i];
                const double v=domain==1?(l+r)*.5:domain==2?(l-r)*.5:0.;
                if(domain==0){sum+=(l*l+r*r)*.5;peak=std::max({peak,std::abs(l),std::abs(r)});}
                else{sum+=v*v;peak=std::max(peak,std::abs(v));}
            }
            const double rms=std::sqrt(sum/fftSize);
            visualFeatures.transient=rms>1.e-8?scalpel::visualfeatures::unit((20*std::log10(std::max(1.,peak/rms))-3)/18):0.f;
        }
    }
    // Only the short publication copy is serialized, not FFT or analysis work.
    {
        const std::lock_guard<std::mutex> lock(analyzerPublicationMutex_);
        // Loss may have occurred during FFT work. Never publish a window
        // already known to precede the newest discontinuity.
        if(!analyzerContinuity_.current(analyzerTransport_.lossEnd()))return;
        publishedAnalyzerFirst_=analyzerContinuity_.first();
        publishedAnalyzerValid_=true;
        publishedAnalyzerContext_={publishedAnalyzerFirst_,routing,analyzerRoutingWindow_.validity(),true};
        publishedAnalyzerContext_.publicationSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        publishedAnalyzerContext_.visualFeatures=visualFeatures;
        publishedAnalyzerContext_.continuousLayoutMotion=analyzerRoutingWindow_.continuousLayoutMotion();
        publishedAnalyzerContext_.epoch=analyzerEpoch_.load(std::memory_order_acquire);
        publishedAnalyzerContext_.layoutKnown=analyzerLayoutPublication_.read(routing.revision(),publishedAnalyzerContext_.layout);
        for (int i = 0; i < labBars; ++i)
        {
            labDb[(size_t)i].store(labFrame[(size_t)i].db);
            labPeakDb[(size_t)i].store(labFrame[(size_t)i].peakDb);
        }
        for (int i = 0; i < spectrumBins; ++i)
            spectrum[(size_t)i].store(nextSpectrum[(size_t)i]);
        measuredAnalyzerDomain_.store(domain);
    }
    publishWeatherAnalysis();
    analyzerHealth_.recordFftFrame();
}

bool PRISMVSTAudioProcessor::isAnalyzerFrameCurrent() const noexcept
{
    const std::lock_guard<std::mutex> lock(analyzerPublicationMutex_);
    return publishedAnalyzerValid_ &&
        publishedAnalyzerFirst_>=analyzerTransport_.lossEnd();
}

void PRISMVSTAudioProcessor::copySpectrum(std::array<float, spectrumBins>& destination) const noexcept
{
    const std::lock_guard<std::mutex> lock(analyzerPublicationMutex_);
    for (int i = 0; i < spectrumBins; ++i)
        destination[(size_t)i] = spectrum[(size_t)i].load();
}

void PRISMVSTAudioProcessor::copyPrismLabBars(
    std::array<float, labBars>& db,
    std::array<float, labBars>& peakValues) const noexcept
{
    int ignoredDomain=0;
    copyPrismLabBars(db,peakValues,ignoredDomain);
}

void PRISMVSTAudioProcessor::copyPrismLabBars(
    std::array<float, labBars>& db,
    std::array<float, labBars>& peakValues, int& measuredDomain,
    scalpel::analysis::AnalyzerFrameContext* context) const noexcept
{
    const std::lock_guard<std::mutex> lock(analyzerPublicationMutex_);
    measuredDomain=measuredAnalyzerDomain_.load();
    if(context){
        *context=publishedAnalyzerContext_;
        context->current=publishedAnalyzerValid_ && publishedAnalyzerFirst_>=analyzerTransport_.lossEnd();
    }
    for (int i = 0; i < labBars; ++i)
    {
        db[(size_t)i] = labDb[(size_t)i].load();
        peakValues[(size_t)i] = labPeakDb[(size_t)i].load();
    }
}

float PRISMVSTAudioProcessor::heldPeak(int index) const noexcept
{
    const auto reading = heldPeaks_[(size_t)index].load(std::memory_order_acquire);
    return (reading >> 32) == bandPeakEpoch_.load(std::memory_order_acquire)
        ? std::bit_cast<float>((std::uint32_t)reading) : kFloorDb;
}

void PRISMVSTAudioProcessor::recordPeak(int index, float peak, std::uint32_t epoch) noexcept
{
    auto& slot = heldPeaks_[(size_t)index];
    const auto previous = slot.load(std::memory_order_relaxed);
    if (peak > kFloorDb && ((previous >> 32) != epoch
        || peak > std::bit_cast<float>((std::uint32_t)previous)))
        slot.store((std::uint64_t{epoch} << 32) | std::bit_cast<std::uint32_t>(peak),
            std::memory_order_release);
}

void PRISMVSTAudioProcessor::updateMeters(const juce::AudioBuffer<float>& buffer, std::uint32_t bandPeakEpoch)
{
    const int n = buffer.getNumSamples();
    float peak = 0.0f;
    std::array<float, 2> channelPeak {};

    for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); ++c)
    {
        const float* x = buffer.getReadPointer(c);
        for (int i = 0; i < n; ++i)
        {
            const float magnitude = std::abs(x[i]);
            peak = juce::jmax(peak, magnitude);
            channelPeak[(size_t)c] = juce::jmax(channelPeak[(size_t)c], magnitude);
        }
    }

    peakDb.store(toDb(peak + 1.0e-9f));
    for (int channel = 0; channel < 2; ++channel)
        channelPeakDb[(size_t)channel].store(toDb(channelPeak[(size_t)channel] + 1.0e-9f));
    recordPeak(numSections, toDb(peak + 1.0e-9f), bandPeakEpoch);
    double leftPower=0,rightPower=0,cross=0,midPower=0,sidePower=0;
    const auto* left=buffer.getReadPointer(0);const auto* right=buffer.getReadPointer(1);
    for(int i=0;i<n;++i){
        const double l=left[i],r=right[i],m=0.5*(l+r),s=0.5*(l-r);
        leftPower+=l*l;rightPower+=r*r;cross+=l*r;midPower+=m*m;sidePower+=s*s;
        const double e=loudWeighting_.energy(left[i],right[i]);
        if(!std::isfinite(e)||e<0.)loudEnergyQueue_.invalidate();
        if(loudWindows_.accept(e)){
            const auto reading=loudWindows_.reading();
            loudLivePublication_.publish(reading);
            if(reading.momentaryValid&&loudEnergyQueue_.push(reading.momentaryEnergy))
                analyzerEvent.signal();
        }
    }
    bandTerritoryMeters[0].store(leftPower>1e-20&&rightPower>1e-20?
        std::clamp(cross/std::sqrt(leftPower*rightPower),-1.0,1.0):1.0);
    bandTerritoryMeters[1].store(std::sqrt(midPower/n));bandTerritoryMeters[2].store(std::sqrt(sidePower/n));
    if(bypassMix.getCurrentValue()>=1.0f){
        gainReductionDb.store(0);bandTerritoryMeters[4].store(0);
        for(auto& band:bandPeakDb_)band.store(-144.f);
        for(auto& band:matrixPeakDb_)band.store(-144.f);
    }


}

void PRISMVSTAudioProcessor::setPolyMatrixForDiagnostics(bool enabled,bool upgradeLegacyOnRecall)
{
    if(enabled&&!polyMatrix_)polyMatrix_=std::make_unique<excalibur::poly::Matrix>();
    if(enabled&&!polyDecay_)polyDecay_=std::make_unique<std::array<excalibur::orca::NativeDecay,4>>();
    polyUpgradeLegacyOnRecall_=enabled&&upgradeLegacyOnRecall;
    // Storage stays alive for the complete instance lifetime. Recall changes
    // only the atomic mode, not ownership of realtime state.
    polyMatrixEnabled_.store(enabled);
}

void PRISMVSTAudioProcessor::processPolyMatrix(juce::AudioBuffer<float>& buffer,unsigned soloMask,int monitorDomain) noexcept
{
    using namespace prism::bands::v2;
    const auto& layout=realtimeBandModel_;
    auto& matrix=*polyMatrix_;
    analyzerChunkSoloMixed_=matrix.soloMask()!=soloMask||matrix.soloTransitionSamplesRemaining()>0;
    matrix.setSoloMask(soloMask);
    const bool decayPowered=bypassMix.getCurrentValue()<1.f||bypassMix.getTargetValue()<1.f;
    constexpr std::array<double,8> ratios{0,2,3,4,6,8,12,20};
    for(int band=0;band<7;++band){
        const auto& b=layout.bands[(size_t)band];
        const auto& shared=bandTerritoryParameters[(size_t)band].values;
        const int legacy=polyBandLegacyDomain_[(size_t)band].load();
        for(int d=0;d<4;++d){
            const int bank=excalibur::routing::polyStorage(legacy,d);
            const auto& v=polyBandParameters_[(size_t)(band*4+bank)];
            Config c;
            c.present=b.present;c.enabled=v[11]->load()>=.5f;
            c.muted=bandMuteParameters[(size_t)band]->load()>=.5f;
            const int mode=juce::roundToInt(v[3]->load());
            c.comp=mode==2?Compressor::dynamics176E:mode==3?Compressor::dynamicsCE1B:Compressor::off;
            c.compOffsetDb=v[2]->load();
            c.compRatio=ratios[(size_t)juce::jlimit(0,7,juce::roundToInt(v[4]->load()))];
            c.detector=static_cast<Detector>(juce::jlimit(0,3,juce::roundToInt(v[5]->load())));
            // Shared PHASE applies once, in the legacy assigned stereo layer.
            c.phase=d==0&&(int)b.domain==0&&shared[13]->load()>=.5f;
            // Each enabled bank owns its optical leveler and MONO switch.
            const auto amount=v[6]->load();
            c.limit=v[10]->load()>=.5f?
                (amount>.001f?juce::jlimit(0.f,1.f,amount*.01f):.35f):0.f;
            matrix.configureBand(d,band,b.left,b.right,c,v[0]->load(),v[1]->load(),
                                 v[7]->load()>=.5f,static_cast<Domain>(b.domain),true);
            (*polyDecay_)[(size_t)d].configure(band,b.left,b.right,(int)excalibur::poly::Matrix::physical(d),
                decayPowered&&c.present&&c.enabled&&v[9]->load()>=.5f&&
                excalibur::poly::Matrix::decayAudible(d,c.muted,static_cast<Domain>(b.domain)));
            for(int slot=0;slot<4;++slot){
                const auto& cv=d==3?polyMasterCarveParameters_[(size_t)(band*4+slot)]:
                    omnisCarveParameters_[(size_t)((band*4+slot)*3+
                      excalibur::routing::storage(legacyCarveRoute_[(size_t)(band*4+slot)].load(),d))];
                surgery::CarveConfig carve;
                carve.enabled=cv[0]->load()>=.5f;carve.hz=cv[1]->load();carve.depthDb=cv[2]->load();
                carve.q=cv[3]->load();carve.thresholdDb=cv[4]->load();carve.dynamic=cv[5]->load()>=.5f;
                carve.gainDb=cv[6]->load();carve.steepness=juce::jlimit(0,3,juce::roundToInt(cv[8]->load()));
                carve.filterType=juce::jlimit(0,9,juce::roundToInt(cv[9]->load()));
                matrix.configureCarve(d,band,slot,carve);
            }
        }
    }
    if(buffer.getNumChannels()>=2){
        for(int d=0;d<4;++d){
            auto& track=(*polyDecay_)[(size_t)d];
            matrix.processStageForDiagnostics(d,buffer.getWritePointer(0),buffer.getWritePointer(1),
                (size_t)buffer.getNumSamples(),track.needsProcessing()?&track:nullptr,true,d==3?monitorDomain:0);
        }
    }
}

void PRISMVSTAudioProcessor::processBandsEngine(juce::AudioBuffer<float>& buffer, std::uint32_t bandPeakEpoch,int editDomain,int monitorDomain,bool usePoly)
{
    using namespace prism::bands::v2;
    // Take one coherent boundary snapshot for the complete block. Host
    // automation can write parameters in any order, so reject an inverted or
    // same-domain-overlapping intermediate state before it reaches either DSP
    // engine. This is fixed-size, allocation-free and lock-free.
    const auto editSequence=magneticEditSequence.load();
    scalpel::bands::Model realtimeModel;
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal) {
        auto& band=realtimeModel.bands[(size_t)bandOrdinal];
        band.present=bandTerritoryParameters[(size_t)bandOrdinal].values[16]->load()>=0.5f;
        band.left=scalpel::bands::hostBoundaryHz(nodeParameters[(size_t)(bandOrdinal*2)][0]->load());
        band.right=scalpel::bands::hostBoundaryHz(nodeParameters[(size_t)(bandOrdinal*2+1)][0]->load());
        band.domain=(scalpel::bands::Domain)juce::jlimit(0,2,juce::roundToInt(
            bandTerritoryParameters[(size_t)bandOrdinal].values[3]->load()));
        band.links={}; // relationships are message-thread state, not DSP data
    }
    if((editSequence%2)==0&&editSequence==magneticEditSequence.load()&&realtimeModel.valid()){
        bool changed=false;
        for(int i=0;i<numSections;++i){
            const auto& a=realtimeBandModel_.bands[(size_t)i];
            const auto& b=realtimeModel.bands[(size_t)i];
            changed|=a.present!=b.present||a.left!=b.left||a.right!=b.right||a.domain!=b.domain;
        }
        if(changed){++analyzerLayoutRevision_;analyzerLayoutPublished_=false;}
        realtimeBandModel_=realtimeModel;
    }
    // Presence and routing must come from the same accepted layout as the
    // boundaries. Mixing a rejected domain with accepted frequencies can
    // still send two overlapping bands to the same DSP path.
    const auto& layout=realtimeBandModel_;
    if(!analyzerLayoutPublished_){
        analyzerLayoutPublication_.publish(analyzerLayoutRevision_,scalpel::analysis::AnalyzerLayout::from(layout));
        analyzerLayoutPublished_=true;
    }
    unsigned presentMask=0;
    for(int band=0;band<numSections;++band)
        if(layout.bands[(size_t)band].present)presentMask|=1u<<band;
    // Use the accepted geometry and callback routing, not a second read of
    // pending host presence or MATRIX enable automation.
    unsigned soloMask=bandSoloMaskForSnapshot(editDomain,usePoly,presentMask);
    if(soloMask==presentMask)soloMask=0;
    // Historical global SPACE/MONO parameters remain for session recall,
    // but they are no longer exposed or allowed to alter this audio path.
    bandTerritoriesEngine.setSpace(50.0);
    bandTerritoriesEngine.setMono(false);
    analyzerChunkSoloMixed_=bandTerritoriesEngine.bandSoloMask()!=soloMask||bandTerritoriesEngine.soloTransitionSamplesRemaining()>0;
    bandTerritoriesEngine.setBandSoloMask(soloMask);
    const bool decayPowered=bypassMix.getCurrentValue()<1.f||bypassMix.getTargetValue()<1.f;
    if(!usePoly)for(int i=0;i<numSections;++i){
        const auto& band=layout.bands[(size_t)i];
        decay_.configure(i,band.left,band.right,(int)band.domain,
            decayPowered&&band.present&&bandTerritoryParameters[(size_t)i].values[2]->load()>=.5f
            &&bandMuteParameters[(size_t)i]->load()<.5f&&decayParameters_[(size_t)i]->load()>=.5f);
    }
    if(usePoly){
        processPolyMatrix(buffer,soloMask,monitorDomain);
    }else{
    for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
        bandTerritoriesEngine.setBandTerritoryGain(bandOrdinal,bandTerritoryParameters[(size_t)bandOrdinal].values[0]->load());
        bandTerritoriesEngine.setBandTerritoryQ(bandOrdinal,bandQParameters[(size_t)bandOrdinal]->load());
        bandTerritoriesEngine.setBandTerritoryMono(bandOrdinal,
            bandTerritoryParameters[(size_t)bandOrdinal].values[1]->load()>=0.5f);
    }
    for(int i=0;i<kNodes;++i)
    {
        Config c;
        const int bandOrdinal=i/2;
        const auto& band=layout.bands[(size_t)bandOrdinal];
        c.hz=i%2==0?band.left:band.right;
        c.gainDb=0.0; // retained obsolete host parameter is ignored
        c.q=nodeParameters[(size_t)i][1]->load();
        c.present=band.present;
        c.enabled=bandTerritoryParameters[(size_t)bandOrdinal].values[2]->load()>=0.5f;
        c.muted=bandMuteParameters[(size_t)bandOrdinal]->load()>=0.5f;
        c.solo=false; // BAND membership is authoritative
        c.domain=static_cast<Domain>(band.domain);
        c.space=50.0; // deprecated invisible BAND SPACE neutralized
        const int mode=juce::roundToInt(dynamicsModeParameters[(size_t)bandOrdinal]->load());
        c.comp=mode==2?Compressor::dynamics176E:mode==3?Compressor::dynamicsCE1B:Compressor::off;
        c.compOffsetDb=dynamicsOffsetParameters[(size_t)bandOrdinal]->load();
        constexpr std::array<double,8> ratios{0,2,3,4,6,8,12,20};
        c.compRatio=ratios[(size_t)juce::jlimit(0,7,juce::roundToInt(dynamicsRatioParameters[(size_t)bandOrdinal]->load()))];
        c.phase=bandTerritoryParameters[(size_t)bandOrdinal].values[13]->load()>=0.5f;
        // The front panel has a dedicated LIMIT switch but no third rotary.
        // A previously neutral 0% hidden amount must not turn LIMIT into a
        // placebo button. Use a musical optical default; the retained host
        // parameter can still override it for saved advanced automation.
        const float amount=bandTerritoryParameters[(size_t)bandOrdinal].values[14]->load();
        c.limit=bandTerritoryParameters[(size_t)bandOrdinal].values[15]->load()>=0.5f?
            (amount<=0.001f?0.35f:juce::jlimit(0.0f,1.0f,amount*0.01f)):0.0f;
        bandTerritoriesEngine.config(i,c);
    }
    // Bounds come from actual BAND handle positions, with smooth acoustic tails.
    for(int bandOrdinal=0;bandOrdinal<surgery::kBandTerritories;++bandOrdinal) {
        const auto& band=layout.bands[(size_t)bandOrdinal];
        const bool enabled=band.present&&bandTerritoryParameters[(size_t)bandOrdinal].values[2]->load()>=0.5f;
        for(auto* engine:{&carveEngine,&signedCarveEngine,&localShapeEngine_}){
            engine->bounds(bandOrdinal,(float)band.left,(float)band.right);
            engine->bandTerritoryEnabled(bandOrdinal,enabled);
            engine->bandTerritoryDomain(bandOrdinal,static_cast<surgery::Channel>(band.domain));
        }
        for(int slot=0;slot<4;++slot)for(int domain=0;domain<3;++domain){
            const int legacy=legacyCarveRoute_[(size_t)(bandOrdinal*4+slot)].load();
            const int storage=excalibur::routing::storage(legacy,domain);
            const auto& values=omnisCarveParameters_[(size_t)((bandOrdinal*4+slot)*3+storage)];
            surgery::CarveConfig c;
            c.enabled=values[0]->load()>=.5f;c.hz=values[1]->load();c.depthDb=values[2]->load();
            c.q=values[3]->load();c.thresholdDb=values[4]->load();c.dynamic=values[5]->load()>=.5f;
            c.channel=static_cast<surgery::Channel>(domain);c.independentChannel=true;
            c.steepness=juce::jlimit(0,3,juce::roundToInt(values[8]->load()));
            const double signedGain=values[6]->load();const bool active=c.enabled;
            const int index=excalibur::routing::engineSlot(slot,domain);
            const int filterType=juce::jlimit(0,9,juce::roundToInt(values[9]->load()));
            // Non-bell shapes operate only on the existing local territory
            // tap. Legacy bells keep their approved signal path and gain.
            auto local=c;local.filterType=filterType;local.enabled=active&&filterType!=0;
            local.gainDb=signedGain;
            localShapeEngine_.configure(bandOrdinal,index,local);
            c.enabled=active&&filterType==0&&signedGain==0.;carveEngine.configure(bandOrdinal,index,c);
            c.enabled=active&&filterType==0&&signedGain!=0.;c.gainDb=signedGain;c.depthDb=0.;
            signedCarveEngine.configure(bandOrdinal,index,c);
        }
    }
    if(buffer.getNumChannels()>=2)
        bandTerritoriesEngine.process(buffer.getWritePointer(0),buffer.getWritePointer(1),
                            (size_t)buffer.getNumSamples(),&signedCarveEngine,
                            decay_.needsProcessing()?&decay_:nullptr,&localShapeEngine_,&carveEngine);
    }
    const auto meters = usePoly?polyMatrix_->meter(3):bandTerritoriesEngine.meter();
    // Local dynamics readouts must follow their edit bank; output peak and
    // correlation continue to describe the final MASTER stage.
    const auto editMeters=usePoly?polyMatrix_->meter(editDomain):meters;
    // Global status is the largest stage reduction, not a sum of unrelated
    // frequency-selective gains. Preserve the local selected-bank dynamics.
    double largestGr=meters.largestGrDb;
    if(usePoly)for(int d=0;d<3;++d)largestGr=std::max(largestGr,polyMatrix_->meter(d).largestGrDb);
    bandTerritoryMeters[0].store(meters.correlation); bandTerritoryMeters[1].store(meters.midRms);
    bandTerritoryMeters[2].store(meters.sideRms); bandTerritoryMeters[3].store(meters.spaceApplied);
    bandTerritoryMeters[4].store(largestGr);
    const bool measuring = bypassMix.getCurrentValue() < 1.f || bypassMix.getTargetValue() < 1.f;
    for (int bandOrdinal=0; bandOrdinal<numSections; ++bandOrdinal) {
        const auto peak = measuring ? std::max(kFloorDb, (float)meters.bandTerritoryPeakDb[(size_t)bandOrdinal]) : kFloorDb;
        if(usePoly){
            const int index=editDomain*numSections+bandOrdinal;
            matrixPeakDb_[(size_t)index].store(peak,std::memory_order_relaxed);
            recordPeak(numSections+1+index,peak,bandPeakEpoch);
        }else{
            bandPeakDb_[(size_t)bandOrdinal].store(peak,std::memory_order_relaxed);
            recordPeak(bandOrdinal,peak,bandPeakEpoch);
        }
        const auto& dynamics=editMeters.dynamics[(size_t)bandOrdinal];
        auto& values=bandDynamics_[(size_t)bandOrdinal];
        values[0].store(measuring?(float)dynamics.detectorDb:-144.f,std::memory_order_relaxed);
        values[1].store(measuring?(float)dynamics.reductionDb:0.f,std::memory_order_relaxed);
        values[2].store(measuring?(float)dynamics.liftDb:0.f,std::memory_order_relaxed);
        bandAppliedCompDb_[(size_t)bandOrdinal].store(measuring?(float)dynamics.appliedDb:0.f,std::memory_order_relaxed);
    }
    // UI may consume a measurement only once. Otherwise stopping the host
    // after a loud block would refresh the red warning indefinitely.
    bandPeakRevision_.fetch_add(1,std::memory_order_release);
    gainReductionDb.store((float)largestGr);
}

// Only fixed-storage DSP objects are reset here. Do not call prepareToPlay,
// which owns JUCE buffers, analyzer queues and worker lifecycle.
void PRISMVSTAudioProcessor::resetWetPathForWake() noexcept
{
    bandTerritoriesEngine.prepare(currentSampleRate);
    if(polyMatrix_)polyMatrix_->prepare(currentSampleRate);
    carveEngine.prepare(currentSampleRate);
    signedCarveEngine.prepare(currentSampleRate);
    localShapeEngine_.prepare(currentSampleRate);
    resetTrackOwners();
    for(auto& section:sectionStates)section={};
    for(auto& pair:splitters)for(auto& filter:pair)filter.reset();
    for(auto& bank:compensators)for(auto& pair:bank)for(auto& filter:pair)filter.reset();
}
void PRISMVSTAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processAudioBlock(buffer,false);
}
void PRISMVSTAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processAudioBlock(buffer,true);
}
void PRISMVSTAudioProcessor::processAudioBlock(juce::AudioBuffer<float>& buffer,bool hostBypass)
{
    // The VST3 host already owns this recursive lock during process().
    // Direct processor users share precisely the same lifecycle exclusion.
    const juce::ScopedLock callbackGuard(getCallbackLock());
    if(!processingPrepared_||shuttingDown_.load(std::memory_order_acquire))return;
    juce::ScopedNoDenormals noDenormals;
    if (buffer.getNumSamples() == 0 || buffer.getNumChannels() < 2) return;
    for(int c=0;c<2;++c){
        auto* samples=buffer.getWritePointer(c);
        for(int i=0;i<buffer.getNumSamples();++i)
            if(!std::isfinite(samples[i]))samples[i]=0.0f;
    }

    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear(c, 0, buffer.getNumSamples());

    float inputPeak = 0.0f;
    for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); ++c)
        inputPeak = juce::jmax(inputPeak, buffer.getMagnitude(c, 0, buffer.getNumSamples()));
    inputPeakDb.store(toDb(inputPeak + 1.0e-9f));

    outputTrimSmoother.setTargetValue(toGain(trimValue->load()));
    // Post-cascade monitoring restores the original immediate M/S
    // audition; it never changes, bypasses or clears any EQ bank.
    // Capture edit/monitor routing once per callback, so a concurrent
    // selector change cannot assign SOLO or measurements to another bank.
    const int editDomain=getCarveEditDomain();
    const bool matrixActive=isPolyMatrixActive();
    const bool modern=matrixActive||engineMode->load()>=0.5f;
    const int masterDomain=matrixActive?(editDomain==1||editDomain==2?editDomain:0):juce::roundToInt(masterDomainValue_->load());
    const int analysisProjection=matrixActive?(editDomain==3?0:editDomain):analyzerDomain_.load();
    masterMidGain_.setTargetValue(masterDomain==2?0.f:1.f);
    masterSideGain_.setTargetValue(masterDomain==1?0.f:1.f);
    const bool powerOff=hostBypass||bypassValue->load()>=.5f;
    // Host bypass callback is immediately dry; the graphical power control
    // uses the established five-millisecond transition.
    if(hostBypass)bypassMix.setCurrentAndTargetValue(1.f);
    if(powerOff){warmupRemaining_=0;bypassMix.setTargetValue(1.f);}
    else if(wetAsleep_){
        resetWetPathForWake();wetAsleep_=false;
        warmupRemaining_=std::max(1,(int)std::lround(currentSampleRate*.005));
        bypassMix.setCurrentAndTargetValue(1.f);
    }
    if(!powerOff&&warmupRemaining_==0)bypassMix.setTargetValue(0.f);
    const auto bandPeakEpoch = bandPeakEpoch_.load(std::memory_order_acquire);
    const int capacity = dryScratch.getNumSamples();
    if (capacity <= 0) return;
    for(int offset=0;offset<buffer.getNumSamples();)
    {
        int count=juce::jmin(capacity,buffer.getNumSamples()-offset);
        if(powerOff&&bypassMix.getCurrentValue()>=1.f){
            if(!wetAsleep_){resetTrackOwners();wetAsleep_=true;}
            // No wet DSP or FFT input while fully powered off.
            analyzerTransport_.skip(count);previousAnalyzerSource_=-1;
            outputTrimSmoother.skip(count);masterMidGain_.skip(count);masterSideGain_.skip(count);
            offset+=count;continue;
        }
        const bool warming=!powerOff&&warmupRemaining_>0;
        if(warming)count=std::min(count,warmupRemaining_);
        // Bound the shutdown work to a nominal five-millisecond quantum;
        // the last processed chunk may extend beyond the exact fade end.
        if(powerOff&&bypassMix.isSmoothing())count=std::min(count,std::max(1,(int)std::ceil(currentSampleRate*.005)));
        for (int c = 0; c < 2; ++c)
            dryScratch.copyFrom(c, 0, buffer, c, offset, count);
        float* channels[] = { buffer.getWritePointer(0, offset), buffer.getWritePointer(1, offset) };
        juce::AudioBuffer<float> chunk(channels, 2, count);
        const bool transitioning=masterMidGain_.isSmoothing()||masterSideGain_.isSmoothing()||bypassMix.isSmoothing();
        const bool bypassed=bypassMix.getCurrentValue()>=1.f;
        if (modern) processBandsEngine(chunk,bandPeakEpoch,editDomain,masterDomain,matrixActive);
        else {
            resetTrackOwners();
            processSevenSectionEngine(chunk);
        }
        const unsigned capturedSolo=matrixActive?polyMatrix_->soloMask():
            modern?bandTerritoriesEngine.bandSoloMask():getAuditionSoloMask();
        // The internal raw-input tap is retained for calibration only.
        // Normal monitoring and explicit SOLO read the processed output.
        const bool input=inputAnalysis_.load()&&capturedSolo==0;
        const int source=input?1:0;
        if(source!=previousAnalyzerSource_){
            analyzerTransport_.skip(1);previousAnalyzerSource_=source;
        }
        // Preserve independent output-spectrum projection in the full stereo domain.
        // Audible MID/SIDE and SOLO still take precedence over analyzer-only projection.
        const int projection=input?analysisProjection:
            ((masterDomain!=0||capturedSolo!=0)?masterDomain:analysisProjection);
        const auto routing=scalpel::analysis::RoutingContext::make(projection,input?0:masterDomain,capturedSolo,
            modern&&(input||!bypassed),!input&&(transitioning||warming||(modern&&analyzerChunkSoloMixed_)),
            modern?analyzerLayoutRevision_:0,input);
        for (int i = 0; i < count; ++i)
        {
            const float gain=outputTrimSmoother.getNextValue();
            const float bypass=bypassMix.getNextValue();
            const float midGain=masterMidGain_.getNextValue(),sideGain=masterSideGain_.getNextValue();
            float wetL=channels[0][i]*gain,wetR=channels[1][i]*gain;
            if(midGain!=1.f||sideGain!=1.f){
                const float mid=(wetL+wetR)*0.5f*midGain;
                const float side=(wetL-wetR)*0.5f*sideGain;
                wetL=mid+side;wetR=mid-side;
            }
            const float dryL=dryScratch.getSample(0,i),dryR=dryScratch.getSample(1,i);
            channels[0][i]=bypass>=1.f?dryL:wetL+bypass*(dryL-wetL);
            channels[1][i]=bypass>=1.f?dryR:wetR+bypass*(dryR-wetR);
        }
        if(input){
            float* raw[]={dryScratch.getWritePointer(0),dryScratch.getWritePointer(1)};
            juce::AudioBuffer<float> rawChunk(raw,2,count);
            pushAnalyzerSamples(rawChunk,routing);
        }else pushAnalyzerSamples(chunk,routing);
        offset+=count;
        if(warming){
            warmupRemaining_-=count;
            if(warmupRemaining_==0)bypassMix.setTargetValue(0.f);
        }
    }
    if(powerOff&&bypassMix.getCurrentValue()>=1.f){
        if(!wetAsleep_){resetTrackOwners();wetAsleep_=true;}
        // Discard the final partially powered analyzer window immediately.
        if(previousAnalyzerSource_>=0){analyzerTransport_.skip(1);previousAnalyzerSource_=-1;}
        for(auto& values:bandDynamics_){values[0].store(-144.f);values[1].store(0.f);values[2].store(0.f);}
        for(auto& value:bandAppliedCompDb_)value.store(0.f);
    }
    updateMeters(buffer, bandPeakEpoch);
}

void PRISMVSTAudioProcessor::writeMagneticMetadata(juce::XmlElement& xml) const
{
    for(int node=0;node<14;++node){
        const auto suffix=juce::String(node);
        xml.setAttribute("magnetReleased"+suffix,magneticReleased_[(size_t)node].load());
        xml.setAttribute("magnetFormer"+suffix,magneticFormer_[(size_t)node].load());
    }
}
void PRISMVSTAudioProcessor::readMagneticMetadata(const juce::XmlElement& xml) noexcept
{
    for(int node=0;node<14;++node){
        const auto suffix=juce::String(node);
        magneticReleased_[(size_t)node].store(juce::jlimit(-1,numSections-1,xml.getIntAttribute("magnetReleased"+suffix,-1)));
        magneticFormer_[(size_t)node].store(juce::jlimit(-1,numSections-1,xml.getIntAttribute("magnetFormer"+suffix,-1)));
    }
}
void PRISMVSTAudioProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()){
        writeMagneticMetadata(*xml);
        xml->setAttribute("excaliburCarveSchema",1);
        xml->setAttribute("excaliburPolyMemorySchema",1);
        xml->setAttribute("excaliburMatrixEnabled",isPolyMatrixActive()?1:0);
        for(int band=0;band<numSections;++band)
            xml->setAttribute("excaliburPolyBandLegacyDomain"+juce::String(band),getPolyBandLegacyDomain(band));
        xml->setAttribute("excaliburEditDomain",getCarveEditDomain());
        // Legacy field retained for older hosts/builds, never save a diagnostic tap.
        xml->setAttribute("excaliburInputAnalysis",0);
        for(int i=0;i<28;++i)xml->setAttribute("excaliburLegacyCarveRoute"+juce::String(i),legacyCarveRoute_[(size_t)i].load());
        copyXmlToBinary(*xml, dest);
    }
}

void PRISMVSTAudioProcessor::setStateInformation(const void* data, int size)
{
    if(shuttingDown_.load(std::memory_order_acquire))return;
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(apvts.state.getType())&&finiteParameterState(*xml,apvts))
        {
            // Legacy states always recall at unity, with processing engaged.
            for(const auto* id:{"surgery_bypass","surgery_output_db"})
                if(xml->getChildByAttribute("id",id)==nullptr){
                    auto* parameter=xml->createNewChildElement("PARAM");
                    parameter->setAttribute("id",id);parameter->setAttribute("value",0.0);
                }
            // Older sessions never opt into a new visual mode implicitly.
            for(const auto* id:{"sonar_weather_mode","sonar_reduced_motion"})
                if(xml->getChildByAttribute("id",id)==nullptr){auto* parameter=xml->createNewChildElement("PARAM");parameter->setAttribute("id",id);parameter->setAttribute("value",juce::String(id)=="sonar_reduced_motion"?1.0:0.0);}
            // Retain legacy two-choice automation unchanged. Missing new
            // selectors recall the old visuals rather than opting in silently.
            if(xml->getChildByAttribute("id","sonar_visual_style")==nullptr){auto* v=xml->createNewChildElement("PARAM");v->setAttribute("id","sonar_visual_style");v->setAttribute("value",0.0);}
            if(xml->getChildByAttribute("id","juke_mode")==nullptr){auto* v=xml->createNewChildElement("PARAM");v->setAttribute("id","juke_mode");const auto* old=xml->getChildByAttribute("id","sonar_weather_mode");v->setAttribute("value",old&&old->getDoubleAttribute("value")>=.5&&xml->getChildByAttribute("id","aura_color")&&xml->getChildByAttribute("id","aura_color")->getDoubleAttribute("value")>=.5?2.0:5.0);}
            // 1.0.7.7 states predate lifecycle/link parameters. Restore their
            // approved seven visible regions; custom saved geometry is preserved.
            for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
                const auto presence=bandTerritoryControlId(bandOrdinal,"present");
                if(xml->getChildByAttribute("id",presence)==nullptr){
                    auto* value=xml->createNewChildElement("PARAM");
                    value->setAttribute("id",presence);value->setAttribute("value",1.0);
                }
                for(const auto* suffix:{"left_link","right_link"}){
                    const auto id=bandTerritoryControlId(bandOrdinal,suffix);
                    if(xml->getChildByAttribute("id",id)==nullptr){
                        auto* value=xml->createNewChildElement("PARAM");
                        value->setAttribute("id",id);value->setAttribute("value",-1.0);
                    }
                }
            }
            // Repair only the withdrawn candidate's exact factory layout.
            // Edited or removed bands keep their saved frequencies.
            constexpr std::array<double,14> previousDefaults{
                20.,50.,65.,125.,160.,315.,400.,800.,1000.,2500.,3150.,8000.,10000.,20000.
            };
            std::array<juce::XmlElement*,14> frequencies {};
            bool previousFactory=true;
            for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
                const auto value=[&](const juce::String& id,double fallback){
                    const auto* parameter=xml->getChildByAttribute("id",id);
                    return parameter?parameter->getDoubleAttribute("value"):fallback;
                };
                if(value(bandTerritoryControlId(bandOrdinal,"present"),1.0)<0.5
                    ||value(bandTerritoryControlId(bandOrdinal,"domain"),0.0)!=0.0
                    ||value(bandTerritoryControlId(bandOrdinal,"left_link"),-1.0)>=0.0
                    ||value(bandTerritoryControlId(bandOrdinal,"right_link"),-1.0)>=0.0)
                    previousFactory=false;
            }
            for(size_t node=0;node<frequencies.size();++node){
                auto* frequency=xml->getChildByAttribute("id",bandNodeId((int)node,"hz"));
                frequencies[node]=frequency;
                if(frequency==nullptr||std::abs(frequency->getDoubleAttribute("value")
                    -previousDefaults[node])>0.005)previousFactory=false;
            }
            if(previousFactory)
                for(size_t node=0;node<frequencies.size();++node)
                    frequencies[node]->setAttribute("value",scalpel::bands::Model::factoryBoundaries[node]);
            // Repair the previous unlinked factory ONLY. New states carry a
            // marker so intentional unlinking is never overwritten on recall.
            if(!xml->hasAttribute("magneticFactoryLinks")){
                bool exactFactory=true;
                for(int band=0;band<numSections;++band){
                    const auto value=[&](const juce::String& id,double fallback){
                        const auto* p=xml->getChildByAttribute("id",id);
                        return p?p->getDoubleAttribute("value"):fallback;
                    };
                    if(value(bandTerritoryControlId(band,"present"),1.0)<.5
                       ||value(bandTerritoryControlId(band,"domain"),0.0)!=0.0
                       ||value(bandTerritoryControlId(band,"left_link"),-1.0)!=-1.0
                       ||value(bandTerritoryControlId(band,"right_link"),-1.0)!=-1.0)exactFactory=false;
                    for(int a=0;a<2;++a){
                        const int node=2*band+a;
                        if(std::abs(value(bandNodeId(node,"hz"),-1.)-scalpel::bands::Model::factoryBoundaries[(size_t)node])>.005)
                            exactFactory=false;
                    }
                }
                if(exactFactory)for(int band=0;band<numSections;++band)
                    for(auto anchor:{scalpel::bands::Anchor::left,scalpel::bands::Anchor::right}){
                        auto* p=xml->getChildByAttribute("id",bandTerritoryControlId(band,
                            anchor==scalpel::bands::Anchor::left?"left_link":"right_link"));
                        p->setAttribute("value",scalpel::bands::Model::factoryLinkCode(band,anchor));
                    }
            }
            // Repair orphaned exact seams in pre-recovery partially linked
            // saves. Completely unlinked layouts remain explicitly free.
            // New saves use schema 2, so intentional future link edits survive.
            if(xml->getIntAttribute("magneticFactoryLinks",0)<2){
                using namespace scalpel::bands;
                Model restored;
                bool anyLink=false;
                for(int i=0;i<count;++i){
                    const auto value=[&](const juce::String& id,double fallback){
                        const auto* p=xml->getChildByAttribute("id",id);
                        return p?p->getDoubleAttribute("value"):fallback;
                    };
                    auto& band=restored.bands[(size_t)i];
                    band.present=value(bandTerritoryControlId(i,"present"),1.)>=.5;
                    band.domain=(Domain)juce::jlimit(0,2,(int)value(bandTerritoryControlId(i,"domain"),0.));
                    band.left=value(bandNodeId(i*2,"hz"),20.);
                    band.right=value(bandNodeId(i*2+1,"hz"),20000.);
                    for(auto anchor:{Anchor::left,Anchor::right}){
                        const auto suffix=juce::String(i*2+(int)anchor);
                        band.released[(size_t)anchor]=juce::jlimit(-1,count-1,xml->getIntAttribute("magnetReleased"+suffix,-1));
                        band.former[(size_t)anchor]=juce::jlimit(-1,count-1,xml->getIntAttribute("magnetFormer"+suffix,-1));
                        const int code=(int)value(bandTerritoryControlId(i,anchor==Anchor::left?"left_link":"right_link"),-1.);
                        if(code>=0&&code<14){restored.link(i,anchor)={code/2,code%2?Anchor::right:Anchor::left};anyLink=true;}
                    }
                }
                if(anyLink&&restored.relinkTouching())
                    for(int i=0;i<count;++i)for(auto anchor:{Anchor::left,Anchor::right}){
                        const auto peer=restored.link(i,anchor);
                        auto* p=xml->getChildByAttribute("id",bandTerritoryControlId(i,anchor==Anchor::left?"left_link":"right_link"));
                        if(p)p->setAttribute("value",peer.band<0?-1:peer.band*2+(peer.anchor==Anchor::right));
                    }
            }
            xml->setAttribute("magneticFactoryLinks",2);
            const auto addDefault=[&](const juce::String& id,double value=0.0){
                if(xml->getChildByAttribute("id",id)!=nullptr)return;
                auto* parameter=xml->createNewChildElement("PARAM");
                parameter->setAttribute("id",id);
                parameter->setAttribute("value",value);
            };
            for(int bandOrdinal=0;bandOrdinal<numSections;++bandOrdinal){
                addDefault(bandTerritoryControlId(bandOrdinal,"dynamics_mode"),1.0);
                addDefault(bandTerritoryControlId(bandOrdinal,"comp_offset"));
                addDefault(bandTerritoryControlId(bandOrdinal,"comp_ratio"));
                addDefault(bandTerritoryControlId(bandOrdinal,"band_q"),1.0);
                addDefault(bandTerritoryControlId(bandOrdinal,"track"));
                addDefault(bandTerritoryControlId(bandOrdinal,"decay"));
                // Old BAND OFF meant spectral mute. Preserve that sound on
                // recall, while new saves explicitly store independent MUTE.
                const auto* oldOn=xml->getChildByAttribute("id",bandTerritoryControlId(bandOrdinal,"on"));
                // The unpublished WP-02 prototype used a legacy BANDS ID.
                // Accept it only when reading saved state; never register it.
                const auto muteId=bandMuteId(bandOrdinal);
                if(auto* oldMute=xml->getChildByAttribute("id",bandTerritoryControlId(bandOrdinal,"mute"))){
                    if(xml->getChildByAttribute("id",muteId)==nullptr)
                        oldMute->setAttribute("id",muteId);
                    else xml->removeChildElement(oldMute,true);
                }
                addDefault(muteId,oldOn&&oldOn->getDoubleAttribute("value")<0.5?1.0:0.0);
                for(int slot=0;slot<4;++slot)addDefault(carveId(bandOrdinal,slot,"gain_db"));
            }
            std::array<int,28> recalledRoutes{};
            const auto value=[&](const juce::String& id,double fallback){
                const auto* p=xml->getChildByAttribute("id",id);
                return p?p->getDoubleAttribute("value"):fallback;
            };
            const bool migrated=xml->getIntAttribute("excaliburCarveSchema",0)>=1;
            for(int band=0;band<7;++band)for(int slot=0;slot<4;++slot){
                const int i=band*4+slot;
                const int d=juce::jlimit(0,2,juce::roundToInt(value(bandTerritoryControlId(band,"domain"),0.)));
                const int ch=juce::jlimit(0,2,juce::roundToInt(value(carveId(band,slot,"domain"),0.)));
                recalledRoutes[(size_t)i]=migrated?juce::jlimit(0,2,xml->getIntAttribute("excaliburLegacyCarveRoute"+juce::String(i),0)):
                    excalibur::routing::migrate(d,ch,value(carveId(band,slot,"gain_db"),0.));
                for(int bank=0;bank<3;++bank)for(const auto* field:{"on","hz","depth","q","threshold","dynamic","gain_db","occupied","steepness","filter_type"}){
                    const auto id=carveBankId(band,slot,bank,field);
                    if(auto* p=apvts.getParameter(id))addDefault(id,p->convertFrom0to1(p->getDefaultValue()));
                }
            }
            // R13.1: keep legacy IDs at their original logical processing domain.
            // The bank route is a migration snapshot, not the selected monitor.
            const bool polyMigrated=xml->getIntAttribute("excaliburPolyMemorySchema",0)>=1;
            std::array<int,numSections> polyRoutes{};
            const auto fillPolyDefault=[&](const juce::String& id){
                if(auto* p=apvts.getParameter(id))addDefault(id,p->convertFrom0to1(p->getDefaultValue()));
            };
            for(int band=0;band<numSections;++band){
                const int legacy=juce::jlimit(0,2,juce::roundToInt(value(bandTerritoryControlId(band,"domain"),0.)));
                polyRoutes[(size_t)band]=polyMigrated?
                    juce::jlimit(0,2,xml->getIntAttribute("excaliburPolyBandLegacyDomain"+juce::String(band),legacy)):legacy;
                for(int bank=1;bank<4;++bank)
                    for(const auto* field:{"gain_db","band_q","comp_offset","dynamics_mode","comp_ratio","detector","limit_amount"})
                        fillPolyDefault(polyBandBankId(band,bank,field));
                for(int bank=1;bank<4;++bank)
                    for(const auto* field:{"mono","solo","decay","limit_on","on"}){
                        const auto id=polyBandBankId(band,bank,field);
                        // Previously ON/OFF was shared. Preserve old bypass
                        // in every new bank when that flag did not yet exist.
                        if(juce::String(field)=="on")addDefault(id,value(bandTerritoryControlId(band,"on"),1.));
                        else fillPolyDefault(id);
                    }
                for(int slot=0;slot<4;++slot)
                    for(const auto* field:{"on","hz","depth","q","threshold","dynamic","gain_db","occupied","steepness","filter_type"})
                        fillPolyDefault(carveBankId(band,slot,3,field));
            }
            addDefault("master_output_domain");
            addDefault("black_blood_optics",0.0);
            addDefault("black_blood_enabled",0.0);
            addDefault("analyze_trace_morph",0.0);
            addDefault("analyze_display_range",60.0);
            addDefault("orca_resonance",0.0);
            // Missing color in historical sessions remains graphite, not new factory red.
            addDefault("aura_color",1.0);
            addDefault("analyze_custom_rgb",scalpel::visualdefaults::legacyGraphite);
            // Treat geometry and metadata as a single recalled transaction.
            magneticEditSequence.fetch_add(1);
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
            // JUCE 8.0.4 AudioParameterBool stores the incoming normalized
            // float, but APVTS compares its snapped denormalized value.
            // A host write of .271823 can therefore survive recalling OFF:
            // APVTS sees OFF already and skips its parameter write.
            // Reconcile only persisted boolean values with the host-facing
            // parameter; do not change continuous values or the state schema.
            for(auto* child=xml->getFirstChildElement();child!=nullptr;child=child->getNextElement()){
                if(!child->hasTagName("PARAM")||!child->hasAttribute("value"))continue;
                auto* parameter=apvts.getParameter(child->getStringAttribute("id"));
                if(parameter==nullptr||!parameter->isBoolean())continue;
                const float expected=parameter->convertTo0to1((float)child->getDoubleAttribute("value"));
                if(parameter->getValue()!=expected)parameter->setValueNotifyingHost(expected);
            }
            for(int i=0;i<28;++i)legacyCarveRoute_[(size_t)i].store(recalledRoutes[(size_t)i]);
            for(int band=0;band<numSections;++band)polyBandLegacyDomain_[(size_t)band].store(polyRoutes[(size_t)band]);
            // The four-bank research VST3 must not fall back to the
            // legacy MASTER/STEREO alias when opening an older session.
            // Existing physical IDs retain their original logical routes;
            // new MASTER storage starts at factory-neutral values.
            // Non-research callers retain the established legacy policy.
            const bool savedMatrix=polyMigrated&&xml->getIntAttribute("excaliburMatrixEnabled",0)==1;
            const bool activateMatrix=polyMatrix_!=nullptr&&(savedMatrix||polyUpgradeLegacyOnRecall_);
            polyMatrixEnabled_.store(activateMatrix);
            const int legacyMonitor=juce::jlimit(0,2,juce::roundToInt(value("master_output_domain",0.)));
            const int defaultEdit=activateMatrix?(legacyMonitor==0?3:legacyMonitor):0;
            setCarveEditDomain(xml->getIntAttribute("excaliburEditDomain",defaultEdit));
            // Migrate old INPUT sessions to the fixed processed-output analyzer.
            setInputAnalysis(false);
            carveRouteRevision_.fetch_add(1);
            readMagneticMetadata(*xml);
            magneticEditSequence.fetch_add(1);
            // A valid recalled state is the new recovery baseline, rather
            // than the previous preset whose domains and metadata are stale.
            if(const auto recalled=readMagneticBandModel();recalled.valid())lastValidBandModel_=recalled;
            sanitizeCrossovers();
            // Resolve old sessions that persisted more than one SOLO flag.
            triggerAsyncUpdate();
        }
}

bool PRISMVSTAudioProcessor::savePreset(const juce::File& file)
{
    juce::MemoryBlock state;getStateInformation(state);
    if (auto xml = getXmlFromBinary(state.getData(),(int)state.getSize())) {
        juce::TemporaryFile temporary(file);
        return xml->writeTo(temporary.getFile())&&temporary.overwriteTargetFileWithTemporary();
    }
    return false;
}

bool PRISMVSTAudioProcessor::loadPreset(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() > 2 * 1024 * 1024) return false;
    auto xml = juce::XmlDocument::parse(file);
    if (!xml || !xml->hasTagName(apvts.state.getType())||!finiteParameterState(*xml,apvts)) return false;
    // Reject arbitrary/empty XML, rather than silently pretending it is a preset.
    if (!xml->getChildByAttribute("id", bandNodeId(0, "hz"))) return false;
    juce::MemoryBlock data;
    copyXmlToBinary(*xml, data);
    setStateInformation(data.getData(), (int)data.getSize());
    return true;
}

void PRISMVSTAudioProcessor::switchComparison()
{
    getStateInformation(comparisonStates[(size_t)comparisonSlot_]);
    const int next = 1 - comparisonSlot_;
    if (comparisonStates[(size_t)next].isEmpty())
        comparisonStates[(size_t)next] = comparisonStates[(size_t)comparisonSlot_];
    const auto& state = comparisonStates[(size_t)next];
    setStateInformation(state.getData(), (int)state.getSize());
    comparisonSlot_ = next;
}

void PRISMVSTAudioProcessor::copyComparison()
{
    getStateInformation(comparisonStates[(size_t)(1 - comparisonSlot_)]);
}

juce::AudioProcessorEditor* PRISMVSTAudioProcessor::createEditor()
{
    return new BandsEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PRISMVSTAudioProcessor();
}
