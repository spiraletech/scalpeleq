#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/SurgeryPrecision.h"
#include "ScalpelModuleCapture.h"
#include "ScalpelAuraNativeTests.h"
#include "ScalpelOmnisNativeTests.h"
#include "ScalpelDimensionsNativeTests.h"
#include "ScalpelSeamlessUITests.h"
#include <cmath>
#include <iostream>
#include <fstream>
#include <memory>

namespace
{
bool setActual(PRISMVSTAudioProcessor& p, const juce::String& id, float value)
{
    if (auto* parameter = p.apvts.getParameter(id))
    {
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
        return true;
    }
    return false;
}

void fillTone(juce::AudioBuffer<float>& buffer,
              float frequency,
              float amplitude,
              double sampleRate,
              int64_t sampleOffset,
              bool antiPhase = false)
{
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float x = amplitude * std::sin(
            2.0f * juce::MathConstants<float>::pi * frequency
            * (float)(sampleOffset + i) / (float)sampleRate);

        buffer.setSample(0, i, x);
        buffer.setSample(1, i, antiPhase ? -x : x);
    }
}

double rms(const juce::AudioBuffer<float>& buffer)
{
    double energy = 0.0;
    const int count = buffer.getNumChannels() * buffer.getNumSamples();

    for (int c = 0; c < buffer.getNumChannels(); ++c)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const double x = buffer.getSample(c, i);
            energy += x * x;
        }

    return count > 0 ? std::sqrt(energy / (double)count) : 0.0;
}

bool finiteBuffer(const juce::AudioBuffer<float>& buffer)
{
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            if (!std::isfinite(buffer.getSample(c, i)))
                return false;
    return true;
}
}

bool runQualityTests();
bool runOmnisRailTests();
bool runWeatherCalibration();
bool runWeatherFieldTests();
bool runStormChassisTests();
int main(int argc,char** argv)
{
    // Keep large processor fixtures off the Windows test entry stack.
    std::cerr<<"Native test entry; processor bytes="<<sizeof(PRISMVSTAudioProcessor)<<'\n';
    if(argc>1&&juce::String(argv[1])=="--weather-calibration")return runWeatherCalibration()?0:71;
    if(argc>1&&juce::String(argv[1])=="--weather-field")return runWeatherFieldTests()?0:72;
    if(argc>1&&juce::String(argv[1])=="--storm-chassis")return runStormChassisTests()?0:73;
    juce::ScopedJuceInitialiser_GUI gui;
    if(argc>1&&juce::String(argv[1])=="--seamless")return verifyScalpelSeamlessUI()?0:81;
    if(argc>1&&juce::String(argv[1])=="--dimensions")return verifyScalpelDimensions()?0:80;
    if(argc>1&&juce::String(argv[1])=="--omnis-rails")return runOmnisRailTests()?0:79;
    if(argc>1&&juce::String(argv[1])=="--omnis")return verifyScalpelOmnisNative()?0:78;
    if(argc>1&&juce::String(argv[1])=="--aura-c01")return verifyScalpelAuraNative()?0:77;
#if JUCE_WINDOWS && JUCE_PLUGINHOST_VST3
    if(argc>2&&juce::String(argv[1])=="--capture-vst3")return captureScalpelModule(argv[2],argc>3&&juce::String(argv[3])=="--poly")?0:76;
    if(argc>2&&juce::String(argv[1])=="--host-editor-lifecycle")return verifyHostedEditorLifecycle(argv[2])?0:85;
    if(argc>2&&juce::String(argv[1])=="--module-unload")return verifyHostedModuleUnload(argv[2])?0:86;
    if(argc>2&&juce::String(argv[1])=="--poly-host")return verifyPolyHostedAudio(argv[2])?0:84;
#endif
    // R13.1 memory proof: unique IDs, independent writes, state recall, and
    // migration of legacy band gain to the original processing domain.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        juce::StringArray ids;
        for(int band=0;band<7;++band)for(int domain=0;domain<4;++domain){
            for(const auto* field:{"gain_db","band_q","comp_offset","dynamics_mode","comp_ratio","detector","limit_amount","mono","solo","decay","limit_on","on"}){
                const auto id=p.polyBandId(band,domain,field);
                if(ids.contains(id)||!p.apvts.getParameter(id)){std::cerr<<"R13.1 BAND ID alias or missing field\n";return 82;}
                ids.add(id);
            }
            for(int slot=0;slot<4;++slot)
                for(const auto* field:{"on","hz","depth","q","threshold","dynamic","gain_db","occupied","steepness","filter_type"}){
                    const auto id=p.polyCarveId(band,slot,domain,field);
                    if(ids.contains(id)||!p.apvts.getParameter(id)){std::cerr<<"R13.1 CARVE ID alias or missing field\n";return 82;}
                    ids.add(id);
                }
        }
        for(int d=0;d<4;++d){
            if(!setActual(p,p.polyBandId(0,d,"gain_db"),float(d*3))||
               !setActual(p,p.polyCarveId(0,0,d,"gain_db"),float(d*2)))return 82;
        }
        juce::MemoryBlock data;p.getStateInformation(data);
        auto recalledOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& recalled=*recalledOwner;recalled.setStateInformation(data.getData(),(int)data.getSize());
        for(int d=0;d<4;++d)
            if(std::abs(recalled.apvts.getRawParameterValue(recalled.polyBandId(0,d,"gain_db"))->load()-float(d*3))>.01f||
               std::abs(recalled.apvts.getRawParameterValue(recalled.polyCarveId(0,0,d,"gain_db"))->load()-float(d*2))>.01f)return 82;
        auto legacyOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& legacy=*legacyOwner;
        setActual(legacy,PRISMVSTAudioProcessor::bandTerritoryControlId(0,"domain"),2.f);
        setActual(legacy,PRISMVSTAudioProcessor::bandTerritoryGainId(0),6.f);
        juce::MemoryBlock old;legacy.getStateInformation(old);
        auto xml=juce::AudioProcessor::getXmlFromBinary(old.getData(),(int)old.getSize());
        if(!xml)return 82;
        xml->removeAttribute("excaliburPolyMemorySchema");
        for(int band=0;band<7;++band)xml->removeAttribute("excaliburPolyBandLegacyDomain"+juce::String(band));
        for(auto* child=xml->getFirstChildElement();child!=nullptr;){
            auto* next=child->getNextElement();
            const auto id=child->getStringAttribute("id");
            if(id.contains("_poly")||id.contains("_omnis3_"))xml->removeChildElement(child,true);
            child=next;
        }
        juce::AudioProcessor::copyXmlToBinary(*xml,old);
        recalled.setStateInformation(old.getData(),(int)old.getSize());
        if(recalled.getPolyBandLegacyDomain(0)!=2||
           recalled.polyBandId(0,2,"gain_db")!=PRISMVSTAudioProcessor::bandTerritoryGainId(0)||
           std::abs(recalled.apvts.getRawParameterValue(recalled.polyBandId(0,2,"gain_db"))->load()-6.f)>.01f||
           std::abs(recalled.apvts.getRawParameterValue(recalled.polyBandId(0,3,"gain_db"))->load())>.01f||
           std::abs(recalled.apvts.getRawParameterValue(recalled.polyCarveId(0,0,3,"gain_db"))->load())>.01f)return 82;
        std::cout<<"R13.1 memory: "<<ids.size()<<" unique parameter IDs, four-bank recall and legacy route migration PASS\n";
    }
    // R04: pluginval writes fractional normalized values even for a
    // boolean. Restore the same logical state and require canonical host
    // values, not just the already-correct APVTS DSP readback.
    {
        auto p=std::make_unique<PRISMVSTAudioProcessor>();
        p->setPolyMatrixForDiagnostics(true,true);
        std::vector<juce::RangedAudioParameter*> switches;
        for(int band=0;band<7;++band)for(int bank=1;bank<4;++bank)
            for(const auto* field:{"mono","solo","decay","limit_on","on"}){
                auto* parameter=p->apvts.getParameter(PRISMVSTAudioProcessor::polyBandBankId(band,bank,field));
                if(!parameter||!parameter->isBoolean())return 92;
                switches.push_back(parameter);
            }
        for(float expected:{0.f,1.f}){
            for(auto* parameter:switches)parameter->setValueNotifyingHost(expected);
            juce::MemoryBlock state;p->getStateInformation(state);
            // Include the exact failing validator value for OFF; for ON
            // exercise the corresponding fractional value in the upper bin.
            for(auto* parameter:switches)parameter->setValueNotifyingHost(expected==0.f?.271823f:.728177f);
            p->setStateInformation(state.getData(),(int)state.getSize());
            for(auto* parameter:switches){
                const auto* raw=p->apvts.getRawParameterValue(parameter->getParameterID());
                if(parameter->getValue()!=expected||!raw||raw->load()!=expected){
                    std::cerr<<"R04 fractional bool recall "<<parameter->getParameterID()
                             <<" expected="<<expected<<" actual="<<parameter->getValue()<<'\n';return 92;
                }
            }
        }
        std::cout<<"R04 fractional boolean recall: 210 cases, host and DSP values canonical PASS\n";
    }
    // R06: exercise the actual processor routing of the retained PHASE
    // host parameter, not only the standalone phase DSP. The modern UI
    // exposes DECAY instead; neither selector nor recall may alias PHASE.
    {
        constexpr int band=3,frames=512;
        const auto phaseId=PRISMVSTAudioProcessor::bandTerritoryControlId(band,"phase");
        for(double rate:{44100.,48000.,96000.})for(int domain=0;domain<3;++domain){
            auto dry=std::make_unique<PRISMVSTAudioProcessor>();
            auto wet=std::make_unique<PRISMVSTAudioProcessor>();
            auto recalled=std::make_unique<PRISMVSTAudioProcessor>();
            for(auto* p:{dry.get(),wet.get(),recalled.get()}){
                p->setPolyMatrixForDiagnostics(true,true);
                p->setCarveEditDomain(3);
            }
            auto layout=wet->magneticBandModel();
            if(domain!=0&&!layout.setDomain(band,static_cast<scalpel::bands::Domain>(domain)))return 93;
            dry->setMagneticBandModel(layout);wet->setMagneticBandModel(layout);
            if(!setActual(*dry,phaseId,0.f)||!setActual(*wet,phaseId,1.f))return 93;
            // Each DECAY storage cell remains independent of shared PHASE.
            for(int d=0;d<4;++d){
                const auto id=wet->polyBandId(band,d,"decay");
                if(id==phaseId||!setActual(*wet,id,1.f)||
                   wet->apvts.getRawParameterValue(phaseId)->load()!=1.f||
                   !setActual(*wet,id,0.f))return 93;
            }
            juce::MemoryBlock state;wet->getStateInformation(state);
            recalled->setStateInformation(state.getData(),(int)state.getSize());
            if(!recalled->isPolyMatrixActive()||
               recalled->apvts.getRawParameterValue(phaseId)->load()!=1.f||
               (int)recalled->magneticBandModel().bands[(size_t)band].domain!=domain)return 93;
            for(auto* p:{dry.get(),wet.get(),recalled.get()})p->prepareToPlay(rate,frames);
            const auto& territory=layout.bands[(size_t)band];
            const double hz=std::sqrt(territory.left*territory.right);
            juce::AudioBuffer<float> a(2,frames),b(2,frames),c(2,frames);
            juce::MidiBuffer midi;
            const int blocks=(int)std::ceil(2.*rate/frames);
            double dryLL=0.,dryRR=0.,dryLR=0.,wetLL=0.,wetRR=0.,wetLR=0.;
            double maxDelta=0.,recallDelta=0.;
            for(int n=0;n<blocks;++n){
                // MASTER and STEREO monitor the same full mix. Switching
                // between them must not select another PHASE owner.
                recalled->setCarveEditDomain(n%2?0:3);
                for(int i=0;i<frames;++i){
                    const double angle=2.*juce::MathConstants<double>::pi*hz*(n*frames+i)/rate;
                    a.setSample(0,i,float(.4*std::sin(angle)));
                    a.setSample(1,i,float(.4*std::sin(angle-1.1)));
                }
                b.makeCopyOf(a,true);c.makeCopyOf(a,true);
                dry->processBlock(a,midi);wet->processBlock(b,midi);recalled->processBlock(c,midi);
                if(!finiteBuffer(a)||!finiteBuffer(b)||!finiteBuffer(c))return 93;
                for(int ch=0;ch<2;++ch)for(int i=0;i<frames;++i){
                    const double x=a.getSample(ch,i),y=b.getSample(ch,i),z=c.getSample(ch,i);
                    maxDelta=std::max(maxDelta,std::abs(x-y));
                    recallDelta=std::max(recallDelta,std::abs(y-z));
                }
                if(n>=blocks/2)for(int i=0;i<frames;++i){
                    const double l=a.getSample(0,i),r=a.getSample(1,i);
                    const double wl=b.getSample(0,i),wr=b.getSample(1,i);
                    dryLL+=l*l;dryRR+=r*r;dryLR+=l*r;
                    wetLL+=wl*wl;wetRR+=wr*wr;wetLR+=wl*wr;
                }
            }
            const double dryCorrelation=dryLR/std::sqrt(std::max(1.e-20,dryLL*dryRR));
            const double wetCorrelation=wetLR/std::sqrt(std::max(1.e-20,wetLL*wetRR));
            const double energyRatio=std::sqrt((wetLL+wetRR)/std::max(1.e-20,dryLL+dryRR));
            std::cout<<"R06 PHASE sr="<<rate<<" domain="<<domain<<" delta="<<maxDelta
                     <<" recall="<<recallDelta<<" correlation="<<dryCorrelation<<"/"<<wetCorrelation
                     <<" energy="<<energyRatio<<'\n';
            if(recallDelta>1.e-7||
               (domain==0?(maxDelta<.01||wetCorrelation<dryCorrelation+.1||
                            !std::isfinite(energyRatio)||energyRatio<.8||energyRatio>1.2):maxDelta!=0.)){
                std::cerr<<"R06 PHASE routing or state recall drift\n";return 93;
            }
            for(auto* p:{dry.get(),wet.get(),recalled.get()})p->releaseResources();
        }
        std::cout<<"R06 PHASE native routing, DECAY storage and recall: nine measured cases PASS\n";
    }
    // R07: exercise rapid host-facing CARVE automation and territory gain
    // together through the real processor, not just an isolated filter.
    // Compare the untouched physical lane against an identical dry instance.
    {
        constexpr int band=4,slot=0;
        std::ofstream report("polyprecision-native-transition-audit.csv");
        report<<"rate,domain,peak,maximum_step,untouched_lane_error,active_delta,recovery_error\n";
        for(double rate:{44100.,48000.,96000.})for(int domain:{1,2}){
            auto ref=std::make_unique<PRISMVSTAudioProcessor>();
            auto live=std::make_unique<PRISMVSTAudioProcessor>();
            for(auto* p:{ref.get(),live.get()}){
                p->setPolyMatrixForDiagnostics(true,true);
                p->setCarveEditDomain(3);
                p->prepareToPlay(rate,512);
            }
            const auto territory=live->magneticBandModel().bands[(size_t)band];
            const double center=std::sqrt(territory.left*territory.right);
            const auto bandGain=live->polyBandId(band,domain,"gain_db");
            const auto carve=[&](const char* f){return live->polyCarveId(band,slot,domain,f);};
            if(!setActual(*live,carve("occupied"),1.f))return 94;
            juce::AudioBuffer<float> a(2,1024),b(2,1024);
            juce::MidiBuffer midi;
            constexpr std::array<int,3> sizes{64,257,1024};
            int64_t sample=0;
            double peak=0.,step=0.,laneError=0.,activeDelta=0.,recovery=0.;
            std::array<double,2> previous{};
            auto render=[&](int frames,bool moving,bool settled){
                a.setSize(2,frames,false,false,true);b.setSize(2,frames,false,false,true);
                for(int i=0;i<frames;++i){
                    const double angle=2.*juce::MathConstants<double>::pi*center*(sample+i)/rate;
                    const double m=.025*std::sin(angle)+.005*std::cos(angle*.71);
                    const double s=.019*std::cos(angle)+.004*std::sin(angle*1.19);
                    a.setSample(0,i,float(m+s));a.setSample(1,i,float(m-s));
                }
                b.makeCopyOf(a,true);ref->processBlock(a,midi);live->processBlock(b,midi);
                if(!finiteBuffer(a)||!finiteBuffer(b))return false;
                for(int i=0;i<frames;++i){
                    const double al=a.getSample(0,i),ar=a.getSample(1,i);
                    const double bl=b.getSample(0,i),br=b.getSample(1,i);
                    const double dm=.5*((bl+br)-(al+ar)),ds=.5*((bl-br)-(al-ar));
                    laneError=std::max(laneError,std::abs(domain==1?ds:dm));
                    if(moving)activeDelta=std::max(activeDelta,std::abs(domain==1?dm:ds));
                    if(settled)recovery=std::max({recovery,std::abs(bl-al),std::abs(br-ar)});
                    peak=std::max({peak,std::abs(bl),std::abs(br)});
                    if(sample+i>0)step=std::max({step,std::abs(bl-previous[0]),std::abs(br-previous[1])});
                    previous={bl,br};
                }
                sample+=frames;return true;
            };
            for(int n=0;n<120;++n){
                const float hz=float(territory.left*std::pow(territory.right/territory.left,.2+.6*(n%17)/16.));
                const float gain=float((n%7)-3)*2.f;
                if(!setActual(*live,bandGain,gain)||
                   !setActual(*live,carve("hz"),hz)||
                   !setActual(*live,carve("q"),.7f+float(n%12)*.65f)||
                   !setActual(*live,carve("gain_db"),n%2?6.f:-6.f)||
                   !setActual(*live,carve("filter_type"),float(n%10))||
                   !setActual(*live,carve("steepness"),float(n%4))||
                   !setActual(*live,carve("on"),n%11?1.f:0.f))return 94;
                if(!render(sizes[(size_t)n%3],true,false))return 94;
            }
            if(!setActual(*live,bandGain,0.f)||!setActual(*live,carve("on"),0.f))return 94;
            // Give the designed filter and gain envelopes time to settle.
            const int tailBlocks=(int)std::ceil(2.*rate/512.);
            for(int n=0;n<tailBlocks;++n)if(!render(512,false,n>=tailBlocks*3/4))return 94;
            report<<rate<<','<<domain<<','<<peak<<','<<step<<','<<laneError<<','<<activeDelta<<','<<recovery<<'\n';
            report.flush();
            std::cout<<"R07 transition rate="<<rate<<" domain="<<domain<<" peak="<<peak
                     <<" step="<<step<<" lane="<<laneError<<" active="<<activeDelta
                     <<" recovery="<<recovery<<'\n';
            // Conservative bounded-signal guard, not a psychoacoustic
            // click-free claim. Active delta prevents a vacuous bypass pass.
            if(peak>1.5||step>.5||laneError>2.e-6||activeDelta<.001||recovery>2.e-4){
                std::cerr<<"R07 native filter transition safety/isolation failure\n";return 94;
            }
            ref->releaseResources();live->releaseResources();
        }
        std::cout<<"R07 native filter transition stress: six rate/domain cases PASS\n";
    }
    // R13.3A: explicitly opt into the research-only native signal path.
    // Parameter writes are through the real APVTS banks, not a mock.
    {
        auto p=std::make_unique<PRISMVSTAudioProcessor>();
        p->setPolyMatrixForDiagnostics(true);
        p->prepareToPlay(48000,512);
        constexpr int band=4;
        if(!setActual(*p,p->polyBandId(band,2,"gain_db"),6.f))return 83;
        const double hz=std::round(std::sqrt(prism::bands::v2::Engine::defaults[band*2]*
                                             prism::bands::v2::Engine::defaults[band*2+1]));
        juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
        double inM=0,inS=0,outM=0,outS=0;
        for(int n=0;n<192;++n){
            for(int i=0;i<512;++i){
                const double phase=2.*juce::MathConstants<double>::pi*hz*(n*512+i)/48000.;
                const double m=.005*std::sin(phase),s=.003*std::cos(phase);
                audio.setSample(0,i,float(m+s));audio.setSample(1,i,float(m-s));
                if(n>=96){inM+=m*m;inS+=s*s;}
            }
            p->processBlock(audio,midi);
            if(n>=96)for(int i=0;i<512;++i){
                const double m=.5*(audio.getSample(0,i)+audio.getSample(1,i));
                const double s=.5*(audio.getSample(0,i)-audio.getSample(1,i));
                outM+=m*m;outS+=s*s;
            }
        }
        const double m=10.*std::log10(outM/inM),s=10.*std::log10(outS/inS);
        if(!std::isfinite(m)||!std::isfinite(s)||std::abs(m)>.08||std::abs(s-6.)>.08){
            std::cerr<<"R13 native APVTS matrix side gain "<<m<<" "<<s<<"\n";return 83;
        }
        p->releaseResources();
        std::cout<<"R13 native APVTS SIDE gain isolation PASS\n";
    }
    // Older saved sessions preserve the exact legacy processing route.
    {
        auto old=std::make_unique<PRISMVSTAudioProcessor>();
        auto recalled=std::make_unique<PRISMVSTAudioProcessor>();
        if(!setActual(*old,PRISMVSTAudioProcessor::bandTerritoryGainId(4),6.f))return 85;
        juce::MemoryBlock state;old->getStateInformation(state);
        auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(),(int)state.getSize());
        if(!xml)return 85;
        xml->removeAttribute("excaliburMatrixEnabled");xml->removeAttribute("excaliburPolyMemorySchema");
        juce::AudioProcessor::copyXmlToBinary(*xml,state);
        recalled->setPolyMatrixForDiagnostics(true);
        recalled->setStateInformation(state.getData(),(int)state.getSize());
        if(recalled->isPolyMatrixActive())return 85;
        old->prepareToPlay(48000,512);recalled->prepareToPlay(48000,512);
        juce::AudioBuffer<float> a(2,512),b(2,512);juce::MidiBuffer midi;
        for(int n=0;n<96;++n){
            for(int i=0;i<512;++i){
                const float x=.03f*std::sin(.13*(n*512+i)),y=.02f*std::cos(.19*(n*512+i));
                a.setSample(0,i,x+y);a.setSample(1,i,x-y);
            }
            b.makeCopyOf(a,true);old->processBlock(a,midi);recalled->processBlock(b,midi);
            for(int ch=0;ch<2;++ch)for(int i=0;i<512;++i)
                if(a.getSample(ch,i)!=b.getSample(ch,i)){std::cerr<<"Legacy path mismatch\n";return 85;}
        }
        old->releaseResources();recalled->releaseResources();
        std::cout<<"Legacy recall identical sample-for-sample PASS\n";
    }
    // R13.6: Native active-MATRIX editor and processor contract. Test the
    // actual graph raster (not FFT pixels) and real bank selectors.
    {
        auto p=std::make_unique<PRISMVSTAudioProcessor>();
        p->setPolyMatrixForDiagnostics(true,true);
        // Reproduce the legacy-recall alias reported by the user: three
        // foreign CARVEs already exist, but MASTER has never been authored.
        {
            auto old=std::make_unique<PRISMVSTAudioProcessor>();
            for(int d=0;d<3;++d){
                const int slot=old->addNeutralCarve(4,d,1000.);
                if(slot!=0||!setActual(*old,old->polyCarveId(4,slot,d,"gain_db"),float(3+d)))return 88;
            }
            juce::MemoryBlock legacy;old->getStateInformation(legacy);
            auto xml=juce::AudioProcessor::getXmlFromBinary(legacy.getData(),(int)legacy.getSize());
            if(!xml)return 88;
            xml->removeAttribute("excaliburMatrixEnabled");
            xml->removeAttribute("excaliburPolyMemorySchema");
            xml->removeAttribute("excaliburEditDomain");
            juce::AudioProcessor::copyXmlToBinary(*xml,legacy);
            p->setStateInformation(legacy.getData(),(int)legacy.getSize());
            if(!p->isPolyMatrixActive()||p->getCarveEditDomain()!=3||p->isCarveOccupied(4,0,3))return 88;
            for(int d=0;d<3;++d)
                if(!p->isCarveOccupied(4,0,d)||
                   std::abs(p->apvts.getRawParameterValue(p->polyCarveId(4,0,d,"gain_db"))->load()-float(3+d))>.011f)return 88;
        }
        p->prepareToPlay(48000,512);
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        editor->setSize(1344,786);
        BandsGraph* graph=nullptr;
        for(auto* c:editor->getChildren())if(auto* g=dynamic_cast<BandsGraph*>(c))graph=g;
        if(!graph)return 86;
        const auto click=[&](const char* name){
            for(auto* c:editor->getChildren())
                if(auto* b=dynamic_cast<juce::TextButton*>(c);b&&b->getButtonText()==name){b->onClick();return true;}
            return false;
        };
        const char* names[]{"STEREO","MID","SIDE","MASTER"};
        constexpr int band=4;
        if(!click("BAND 5")||!click("CARVE")||!click("MASTER"))return 86;
        // Inspect the real selected-bank raster without boot animation.
        // The optical FFT remains independent and is intentionally excluded.
        auto raster=[&](){
            graph->setBootProgress(-1.);graph->setDisplayVisibility(1.);
            graph->createComponentSnapshot(graph->getLocalBounds());
            return graph->carveOverlayForDiagnostics();
        };
        const auto same=[](const juce::Image& a,const juce::Image& b){
            if(!a.isValid()||!b.isValid()||a.getBounds()!=b.getBounds())return false;
            for(int y=0;y<a.getHeight();++y)for(int x=0;x<a.getWidth();++x)
                if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))return false;
            return true;
        };
        // Real composited CARVE layer must be entirely transparent in
        // empty MASTER on all three shelves, even with legacy foreign CARVEs.
        const auto transparent=[](const juce::Image& image){
            if(!image.isValid())return false;
            for(int y=0;y<image.getHeight();++y)for(int x=0;x<image.getWidth();++x)
                if(image.getPixelAt(x,y).getAlpha()!=0)return false;
            return true;
        };
        for(const auto* page:{"BAND MODE","CARVE","ANALYZE"}){
            if(!click(page)||!click("MASTER")||!transparent(raster())){
                std::cerr<<"R13.6E recalled foreign CARVE pixels on "<<page<<'\n';return 88;
            }
        }
        if(!click("CARVE"))return 88;
        for(int d=0;d<3;++d)p->removeCarve(band,0,d);
        const auto emptyMaster=raster();
        if(!transparent(emptyMaster))return 86;
        std::cout<<"R13.6E legacy recall: zero foreign MASTER CARVE pixels across all shelves PASS\n";
        const std::array<float,4> gains{2.f,-3.f,6.f,3.f};
        std::array<juce::Image,4> bankRasters{};
        for(int d=0;d<4;++d){
            if(!click(names[d])||p->getCarveEditDomain()!=d||p->getMasterDomain()!=0)return 86;
            const int slot=p->addNeutralCarve(band,d,1000.);
            if(slot!=0||!setActual(*p,p->editCarveId(band,slot,"q"),2.f)||
               !setActual(*p,p->editCarveId(band,slot,"gain_db"),gains[(size_t)d]))return 86;
            bankRasters[(size_t)d]=raster();
            if(!bankRasters[(size_t)d].isValid())return 86;
            if(d<3){
                if(!click("MASTER")||p->isCarveOccupied(band,0,3)||!same(emptyMaster,raster())){
                    std::cerr<<"R13.6 foreign CARVE visible in MASTER: "<<d<<'\n';return 86;
                }
            }
        }
        if(same(emptyMaster,bankRasters[3]))return 86;
        // All numbered menu commands use the same restoration transaction.
        // Verify removal and both button/graph paths without altering any
        // of the four banks' CARVE memories, for every slot including ends.
        for(int removed=0;removed<7;++removed){
            const auto original=p->magneticBandModel();
            auto layout=original;layout.remove(removed);p->setMagneticBandModel(layout);
            if(p->magneticBandModel().bands[(size_t)removed].present||
               !graph->canRestoreBandFromMenu(removed)||!graph->restoreBandFromMenu(removed))return 89;
            const auto restored=p->magneticBandModel();
            if(!restored.valid()||!restored.bands[(size_t)removed].present)return 89;
            for(int b=0;b<7;++b)
                if(restored.bands[(size_t)b].left!=original.bands[(size_t)b].left||
                   restored.bands[(size_t)b].right!=original.bands[(size_t)b].right)return 89;
            layout=restored;layout.remove(removed);p->setMagneticBandModel(layout);
            const auto& old=layout.bands[(size_t)removed];
            if(!graph->restoreBandFromMenu(removed,std::sqrt(old.left*old.right))||
               !p->magneticBandModel().valid())return 89;
            // Explicit graph placement can choose different legal edges;
            // restore fixture geometry before the original audio test.
            p->setMagneticBandModel(original);
            for(int d=0;d<4;++d)
                if(std::abs(p->apvts.getRawParameterValue(p->polyCarveId(band,0,d,"gain_db"))->load()-gains[(size_t)d])>.011f)return 89;
        }
        if(!click("BAND 5")||!click("MASTER")||!same(bankRasters[3],raster()))return 89;
        std::cout<<"R13.6F restore all seven band menu commands; non-overlap and all four CARVE memories PASS\n";
        // Switching view must not alter any bank's visual raster or DSP
        // settings. All four stages run before the selected monitor projection.
        juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
        auto measure=[&](double expectedMid,double expectedSide,int frames=512){
            juce::AudioBuffer<float> measuredAudio(2,frames);
            const int blocks=(81920+frames-1)/frames;
            const int settle=blocks*3/5;
            double im=0,is=0,om=0,os=0;
            for(int n=0;n<blocks;++n){
                for(int i=0;i<frames;++i){
                    const double phase=2.*juce::MathConstants<double>::pi*1000.*(n*frames+i)/48000.;
                    const double m=.005*std::sin(phase),s=.003*std::cos(phase);
                    measuredAudio.setSample(0,i,float(m+s));measuredAudio.setSample(1,i,float(m-s));
                    if(n>=settle){im+=m*m;is+=s*s;}
                }
                p->processBlock(measuredAudio,midi);
                if(n>=settle)for(int i=0;i<frames;++i){
                    const double m=.5*(measuredAudio.getSample(0,i)+measuredAudio.getSample(1,i));
                    const double s=.5*(measuredAudio.getSample(0,i)-measuredAudio.getSample(1,i));
                    om+=m*m;os+=s*s;
                }
            }
            const double m=10.*std::log10(om/im),s=10.*std::log10(os/is);
            const auto matches=[](double actual,double expected){
                // -144 denotes a rejected lane, not a finite gain target.
                return expected<=-140.?actual<=-100.:
                    std::isfinite(actual)&&std::abs(actual-expected)<=.3;
            };
            if(!matches(m,expectedMid)||!matches(s,expectedSide)){
                std::cerr<<"R13.6 actual CARVE MID/SIDE "<<m<<" "<<s<<" expected "<<expectedMid<<" "<<expectedSide<<'\n';return false;
            }
            return true;
        };
        // A stale legacy output parameter must not override the MATRIX
        // selection. Check actual M/S level with no BAND solo engaged.
        if(!setActual(*p,"master_output_domain",2.f)||p->getMasterDomain()!=0)return 86;
        for(int d=0;d<4;++d){
            if(!click(names[d])||p->getAuditionSoloMask()!=0||
               p->getOutputMonitorDomain()!=(d==1||d==2?d:0)||
               !same(bankRasters[(size_t)d],raster())||
               !measure(d==2?-144.:2.,d==1?-144.:11.))return 86;
        }
        // Explicit solo narrows the currently auditioned lane to a BAND.
        const auto audition=[&](int domain){
            double m2=0.,s2=0.;
            for(int n=0;n<96;++n){
                for(int i=0;i<512;++i){
                    const double phase=2.*juce::MathConstants<double>::pi*1000.*(n*512+i)/48000.;
                    const float m=float(.005*std::sin(phase)),s=float(.003*std::cos(phase));
                    audio.setSample(0,i,m+s);audio.setSample(1,i,m-s);
                }
                p->processBlock(audio,midi);
                if(n>=64)for(int i=0;i<512;++i){
                    const double m=.5*(audio.getSample(0,i)+audio.getSample(1,i));
                    const double s=.5*(audio.getSample(0,i)-audio.getSample(1,i));
                    m2+=m*m;s2+=s*s;
                }
            }
            const double keep=domain==2?s2:m2,reject=domain==2?m2:s2;
            if(!std::isfinite(keep)||keep<1e-6||reject>keep*1e-10){
                std::cerr<<"R13.6C M/S audition leakage "<<domain<<" "<<m2<<" "<<s2<<'\n';return false;
            }
            return true;
        };
        if(!click("SIDE")||!setActual(*p,p->polyBandId(band,2,"solo"),1.f)||
           !audition(2)||!click("MID")||p->getAuditionSoloMask()!=0||
           !setActual(*p,p->polyBandId(band,1,"solo"),1.f)||!audition(1)||
           !click("MASTER")||p->getAuditionSoloMask()!=0||!measure(2.,11.)||
           !click("SIDE")||p->getAuditionSoloMask()!=(1u<<band))return 87;
        for(int d:{1,2})if(!setActual(*p,p->polyBandId(band,d,"solo"),0.f))return 87;
        // SIDE reset and removal must never modify STEREO/MID/MASTER.
        if(!click("SIDE")||!p->resetCarveNode(band,0)||
           std::abs(p->getEditCarveGainDb(band,0))>.011f)return 86;
        for(int d:{0,1,3}){
            if(!click(names[d])||std::abs(p->getEditCarveGainDb(band,0)-gains[(size_t)d])>.011f||
               !same(bankRasters[(size_t)d],raster()))return 86;
        }
        if(!click("SIDE"))return 86;
        p->removeCarve(band,0,2);
        if(p->isCarveOccupied(band,0,2)||!measure(-144.,5.)||
           !click("MASTER")||!measure(2.,5.))return 86;
        // Independent switches and the displayed native BAND gain dial.
        juce::Slider* gainDial=nullptr;
        for(auto* child:editor->getChildren())
            if(child->getComponentID()=="band-gain-dial")gainDial=dynamic_cast<juce::Slider*>(child);
        if(!gainDial)return 90;
        for(int d=0;d<4;++d){
            for(const auto* field:{"mono","solo","decay","limit_on","on"}){
                const bool target=juce::String(field)=="on"?d!=2:d==2;
                if(!setActual(*p,p->polyBandId(band,d,field),target?1.f:0.f))return 90;
            }
            if(!setActual(*p,p->polyBandId(band,d,"gain_db"),float(d*6-12)))return 90;
        }
        if(!click("BAND MODE"))return 90;
        const auto buttonState=[&](const char* name,bool expected){
            for(auto* child:editor->getChildren())
                if(auto* button=dynamic_cast<juce::TextButton*>(child);
                   button&&button->getButtonText()==name&&button->isVisible())
                    return button->getToggleState()==expected;
            return false;
        };
        for(int d=0;d<4;++d){
            if(!click(names[d])||std::abs(gainDial->getValue()-double(d*6-12))>.011||
               !buttonState("MONO",d==2)||!buttonState("SOLO",d==2)||
               !buttonState("DECAY",d==2)||!buttonState("LIMIT",d==2)||
               !buttonState("ON",d!=2)||!buttonState("OFF",d==2))return 90;
            for(const auto* field:{"mono","solo","decay","limit_on","on"}){
                const bool target=juce::String(field)=="on"?d!=2:d==2;
                if((p->apvts.getRawParameterValue(p->editBandSwitchId(band,field))->load()>=.5f)!=target)return 90;
            }
        }
        for(int d=0;d<4;++d){
            p->removeCarve(band,0,d);
            for(const auto* field:{"mono","solo","decay","limit_on","on"})
                if(!setActual(*p,p->polyBandId(band,d,field),juce::String(field)=="on"?1.f:0.f))return 90;
        }
        // Read the real dial, then measure independent cumulative dB in
        // MASTER, with all CARVE/dynamics switches neutralized.
        for(int d=0;d<4;++d)if(!setActual(*p,p->polyBandId(band,d,"gain_db"),0.f))return 90;
        for(int d=0;d<4;++d){
            if(!click(names[d]))return 90;
            for(double db:{-6.,6.}){
                if(!click(names[d]))return 90;
                gainDial->setValue(db,juce::sendNotificationSync);
                if(std::abs(p->apvts.getRawParameterValue(p->polyBandId(band,d,"gain_db"))->load()-db)>.011||
                   !click("MASTER")||!measure(d==2?0.:db,d==1?0.:db))return 90;
            }
            if(!setActual(*p,p->polyBandId(band,d,"gain_db"),0.f))return 90;
        }
        // CB-006: stale legacy engine automation cannot disable MATRIX.
        if(!click("MASTER")||!setActual(*p,"roots_engine_mode",0.f)||
           !setActual(*p,p->polyBandId(band,2,"gain_db"),6.f)||!measure(0.,6.)||
           !measure(0.,6.,1537)||!click("SIDE")||!measure(-144.,6.,1537)||
           !click("MASTER")||!setActual(*p,"roots_engine_mode",1.f)||
           !setActual(*p,p->polyBandId(band,2,"gain_db"),0.f))return 91;
        // CB-002: same tone fixture, distinct M/S amplitudes.
        // Compare the final-stage local peak (not output or true peak).
        p->resetPeakHold();
        if(!click("MID")||!measure(0.,-144.))return 91;
        const auto midPeak=p->getBandPeakDb(band);
        const auto midHeld=p->getHeldBandPeakDb(band);
        if(!click("SIDE")||!measure(-144.,0.))return 91;
        const auto sidePeak=p->getBandPeakDb(band);
        if(!std::isfinite(midPeak)||!std::isfinite(sidePeak)||
           std::abs((midPeak-sidePeak)-20.*std::log10(.005/.003))>.4||
           !click("MID")||std::abs(p->getHeldBandPeakDb(band)-midHeld)>.01f)return 91;
        std::cout<<"CB MATRIX authority and projected local BAND peak isolation PASS\n";
        std::cout<<"R13.7 independent BAND switch IDs, actual button states, native gain dial and measured signed dB PASS\n";
        editor.reset();p->releaseResources();
        std::cout<<"R13.6 active four-domain native raster, CARVE audio and SIDE isolation PASS\n";
    }
    // New/reset CARVEs start at 0% tightness without migrating existing Q.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)for(int slot=0;slot<4;++slot){
            const auto id=PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"q");
            if(surgery::precision::tightnessPercent(p.apvts.getRawParameterValue(id)->load())!=0.f)return 74;
        }
        const auto id=PRISMVSTAudioProcessor::carveId(0,0,"q");
        setActual(p,id,2.f);
        juce::MemoryBlock saved;p.getStateInformation(saved);
        auto recalledOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& recalled=*recalledOwner;recalled.setStateInformation(saved.getData(),(int)saved.getSize());
        if(std::abs(recalled.apvts.getRawParameterValue(id)->load()-2.f)>.001f)return 75;
    }
    // Hosts can send fractions to discrete parameters before a state recall.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        auto* band = p.apvts.getParameter(PRISMVSTAudioProcessor::bandTerritoryControlId(2,"present"));
        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        band->setValueNotifyingHost(0.67142f);
        p.setStateInformation(saved.getData(), (int)saved.getSize());
        if (!band->isBoolean() || band->getValue() != 1.0f)
        {
            std::cerr << "Band presence failed to restore as a canonical host boolean\n";
            return 77;
        }
    }
    // Keep BANDS distinct in FL Studio's plugin database / VST3 identity.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        if (p.getName() != "SCALPEL +")
        {
            std::cerr << "ROOTS plugin host-visible name mismatch\n";
            return 1;
        }
    }
    // The FFT visualizer never adds host-reported audio buffering latency.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        if(p.getLatencySamples()!=0)return 31;
    }
    // Ultra Q must be host-editable, not just an extended rotary visual.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        const auto id=PRISMVSTAudioProcessor::carveId(3,0,"q");
        if(!setActual(p,id,95.333f))return 29;
        const auto* v=p.apvts.getRawParameterValue(id);
        if(v==nullptr||std::abs(v->load()-95.333f)>0.0011f)return 30;
    }
    // Q parameter has milli-Q resolution and a recalled heatmap switch.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        const auto id=PRISMVSTAudioProcessor::carveId(0,0,"q");
        const auto* q=p.apvts.getParameter(id);
        if(q==nullptr)return 26;
        setActual(p,id,1.234f);
        const auto* raw=p.apvts.getRawParameterValue(id);
        if(raw==nullptr||std::abs(raw->load()-1.234f)>0.0011f)return 27;
        const auto* view=p.apvts.getRawParameterValue("surgery_heat_view");
        if(view==nullptr||view->load()>=0.5f)return 28;
    }
    // SURGERY CARVE: a new instance owns 28 distinct but initially OFF slots.
    // Host IDs and parameter defaults must agree; selecting a BAND is not activation.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        int off=0;
        for(int bandOrdinal=0;bandOrdinal<surgery::kBandTerritories;++bandOrdinal){
            for(int slot=0;slot<surgery::kSlots;++slot){
                const auto id=PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"on");
                auto* parameter=p.apvts.getParameter(id);
                const auto* raw=p.apvts.getRawParameterValue(id);
                if(parameter==nullptr||raw==nullptr||
                   raw->load()>=0.5f||parameter->getDefaultValue()>=0.5f){
                    std::cerr<<"CARVE must start OFF: ROOT "<<bandOrdinal+1
                             <<" C"<<slot+1<<"\n";return 23;
                }
                ++off;
            }
        }
        if(off!=28)return 24;
        const auto target=PRISMVSTAudioProcessor::carveId(2,3,"on");
        const auto neighbor=PRISMVSTAudioProcessor::carveId(2,2,"on");
        if(!setActual(p,target,1.0f) ||
           p.apvts.getRawParameterValue(target)->load()<0.5f ||
           p.apvts.getRawParameterValue(neighbor)->load()>=0.5f)
            return 25;
        std::cerr<<"SURGERY 28 CARVEs default OFF; C4 enables independently\n";
    }
    // BAND SOLO membership: every combination, independent host flags,
    // message-thread reconciliation, MUTE/OFF and state recall.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        const auto soloId=[](int band){return PRISMVSTAudioProcessor::bandTerritorySoloId(band);};
        for(unsigned mask=0;mask<128;++mask){
            for(int band=0;band<7;++band)
                if(!setActual(p,soloId(band),(mask&(1u<<band))?1.f:0.f))return 1;
            juce::Timer::callPendingTimersSynchronously();
            if(p.getBandSoloMask()!=mask)return 1;
            for(int band=0;band<7;++band)
                if((p.apvts.getRawParameterValue(soloId(band))->load()>=.5f)!=bool(mask&(1u<<band)))return 1;
        }
        if(!setActual(p,PRISMVSTAudioProcessor::bandMuteId(0),1.f)
           ||!setActual(p,PRISMVSTAudioProcessor::bandTerritoryControlId(0,"on"),0.f)
           ||p.getBandSoloMask()!=127u)return 1;
        juce::MemoryBlock state;p.getStateInformation(state);
        auto recalledOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& recalled=*recalledOwner;recalled.setStateInformation(state.getData(),(int)state.getSize());
        if(recalled.getBandSoloMask()!=127u)return 1;
        if(!setActual(recalled,soloId(2),0.f)||recalled.getBandSoloMask()!=123u)return 1;
        if(!setActual(recalled,PRISMVSTAudioProcessor::bandTerritoryControlId(0,"present"),0.f)
           ||recalled.getBandSoloMask()!=122u)return 1;
        std::cerr<<"WP03 BAND SOLO: 128 combinations, independent MUTE/OFF, presence and state recall passed\n";
    }
    // BANDS UI/host contract: every effect belongs to one of seven BANDS,
    // never to one of fourteen frequency-boundary handles.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        for(int bandOrdinal=0;bandOrdinal<PRISMVSTAudioProcessor::numSections;++bandOrdinal){
            for(const char* suffix:{"on","space","threshold","comp","domain","detector"})
                if(p.apvts.getParameter(
                    PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,suffix))==nullptr){
                    std::cerr<<"ROOT parent parameter missing: "<<suffix<<"\n";
                    return 1;
                }
            if(p.apvts.getParameter(PRISMVSTAudioProcessor::bandTerritoryGainId(bandOrdinal))==nullptr)
                return 1;
        }
        const auto bandTerritory0=PRISMVSTAudioProcessor::bandTerritoryControlId(0,"space");
        const auto bandTerritory1=PRISMVSTAudioProcessor::bandTerritoryControlId(1,"space");
        if(!setActual(p,bandTerritory0,5.0f) ||
           p.apvts.getRawParameterValue(bandTerritory0)->load()!=5.0f ||
           p.apvts.getRawParameterValue(bandTerritory1)->load()!=50.0f)
            return 1;
        // The global stereo-space control is independent of selected BAND.
        if(!setActual(p,"roots_space",0.0f) ||
           p.apvts.getRawParameterValue("roots_space")->load()!=0.0f)
            return 1;
        std::cerr<<"ROOTS parent control IDs, independence, and stereo-space passed\n";
    }
    std::cerr << "TEST 1 schema" << std::endl;
    // -------------------------------------------------------------------------
    // Contract: seven named sections, six crossovers, no legacy master bypass.
    {
        auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);

        if (PRISMVSTAudioProcessor::numSections != 7
            || PRISMVSTAudioProcessor::numCrossovers != 6)
        {
            std::cerr << "PRISM must expose seven sections and six crossovers\n";
            return 1;
        }

        p->prepareToPlay(48000.0, 512);
        if (p->getLatencySamples() != 0)
        {
            std::cerr << "PRISM must report zero intentional latency\n";
            return 11;
        }

        for (int s = 0; s < PRISMVSTAudioProcessor::numSections; ++s)
        {
            for (const auto& suffix : {
                     "on", "solo", "input_db", "output_db",
                     "attack_ms", "release_ms", "width_pct", "onyx_pct",
                     "threshold_db", "ratio", "curve" })
            {
                if (p->apvts.getParameter(PRISMVSTAudioProcessor::sectionId(s, suffix)) == nullptr)
                {
                    std::cerr << "Missing section parameter: "
                              << PRISMVSTAudioProcessor::sectionId(s, suffix) << "\n";
                    return 2;
                }
            }
        }

        for (int x = 0; x < PRISMVSTAudioProcessor::numCrossovers; ++x)
            if (p->apvts.getParameter(PRISMVSTAudioProcessor::crossoverId(x)) == nullptr)
            {
                std::cerr << "Missing crossover parameter\n";
                return 3;
            }

        if (p->apvts.getParameter("master_bypass") != nullptr
            || p->apvts.getParameter("master_trim") != nullptr
            || p->apvts.getParameter("ceiling") != nullptr
            || p->apvts.getParameter("band1_freq") != nullptr)
        {
            std::cerr << "Legacy master/node parameters survived migration\n";
            return 4;
        }
    }

    std::cerr << "TEST 2 off mute" << std::endl;
    // -------------------------------------------------------------------------
    // OFF means muted. A soloed-but-OFF section must produce silence.
    {
        auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);
        p->prepareToPlay(48000.0, 512);

        setActual(*p, PRISMVSTAudioProcessor::sectionId(1, "solo"), 1.0f);
        setActual(*p, PRISMVSTAudioProcessor::sectionId(1, "on"), 0.0f);

        juce::AudioBuffer<float> b(2, 512);
        juce::MidiBuffer midi;
        fillTone(b, 90.0f, 0.6f, 48000.0, 0);
        p->processBlock(b, midi);

        if (b.getMagnitude(0, 0, b.getNumSamples()) > 1.0e-7f
            || b.getMagnitude(1, 0, b.getNumSamples()) > 1.0e-7f)
        {
            std::cerr << "OFF section is not muted\n";
            return 5;
        }
    }

    std::cerr << "TEST 3 solo" << std::endl;
    // -------------------------------------------------------------------------
    // SOLO means audible isolation, and the section path must remain finite.
    {
        auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);
        p->prepareToPlay(48000.0, 512);
        setActual(*p, PRISMVSTAudioProcessor::sectionId(1, "solo"), 1.0f);

        juce::AudioBuffer<float> b(2, 512);
        juce::MidiBuffer midi;

        for (int block = 0; block < 12; ++block)
        {
            fillTone(b, 90.0f, 0.5f, 48000.0, (int64_t)block * 512);
            p->processBlock(b, midi);
        }

        if (!finiteBuffer(b) || rms(b) < 0.005)
        {
            std::cerr << "SOLO section is silent or unstable\n";
            return 6;
        }
    }

    std::cerr << "TEST 4 neutral" << std::endl;
    // -------------------------------------------------------------------------
    // Neutral seven-way reconstruction must not grossly change amplitude.
    {
        auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);
        p->prepareToPlay(48000.0, 512);

        juce::AudioBuffer<float> b(2, 512);
        juce::AudioBuffer<float> dry(2, 512);
        juce::MidiBuffer midi;

        double dryRms = 0.0;
        double wetRms = 0.0;

        for (int block = 0; block < 48; ++block)
        {
            fillTone(b, 1000.0f, 0.35f, 48000.0, (int64_t)block * 512);
            dry.makeCopyOf(b);
            p->processBlock(b, midi);

            if (block == 47)
            {
                dryRms = rms(dry);
                wetRms = rms(b);
            }
        }

        if (!finiteBuffer(b) || dryRms <= 1.0e-9)
        {
            std::cerr << "Neutral reconstruction test invalid\n";
            return 7;
        }

        const double ratio = wetRms / dryRms;
        if (ratio < 0.80 || ratio > 1.20)
        {
            std::cerr << "Neutral crossover reconstruction amplitude drift: " << ratio << "\n";
            return 8;
        }
    }

    std::cerr << "TEST 5 50-percent widen cap and real stereo activity" << std::endl;
    // -------------------------------------------------------------------------
    // The legacy width_pct host parameter remains 0..200 for old sessions;
    // 100 is neutral, 150 is maximum +50% stereo widening.
    {
        const int mid = 4;
        const auto measure = [mid](float storedWidth, float* stereoMeter = nullptr)
        {
            auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);
            p->prepareToPlay(48000.0, 512);
            setActual(*p, PRISMVSTAudioProcessor::sectionId(mid, "solo"), 1.0f);
            setActual(*p, PRISMVSTAudioProcessor::sectionId(mid, "width_pct"), storedWidth);
            juce::AudioBuffer<float> b(2, 512);
            juce::MidiBuffer midi;
            for (int block = 0; block < 24; ++block)
            {
                fillTone(b, 1000.0f, 0.35f, 48000.0, (int64_t)block * 512, true);
                p->processBlock(b, midi);
            }
            if (stereoMeter != nullptr)
                *stereoMeter = p->getStereoActivity(mid);
            return rms(b);
        };

        float measuredStereo = 0.0f;
        const double neutral = measure(100.0f);
        const double minLegacy = measure(0.0f);
        const double expanded = measure(150.0f, &measuredStereo);
        const double capped = measure(200.0f);

        if (neutral < 0.005 || std::abs(minLegacy / neutral - 1.0) > 0.04
            || expanded / neutral < 1.35 || expanded / neutral > 1.65
            || std::abs(capped / expanded - 1.0) > 0.04
            || measuredStereo < 0.7f)
        {
            std::cerr << "WIDTH cap/neutral/real-signal stereo meter failed\n";
            return 9;
        }
    }

    std::cerr << "TEST 6 sanitize" << std::endl;
    // -------------------------------------------------------------------------
    // Invalid crossover ordering must repair without changing the 7-section law.
    {
        auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);
        setActual(*p, PRISMVSTAudioProcessor::crossoverId(4), 11000.0f);
        setActual(*p, PRISMVSTAudioProcessor::crossoverId(5), 900.0f);
        p->prepareToPlay(48000.0, 512);

        float previous = 20.0f;
        for (int x = 0; x < PRISMVSTAudioProcessor::numCrossovers; ++x)
        {
            const auto* value = p->apvts.getRawParameterValue(PRISMVSTAudioProcessor::crossoverId(x));
            if (value == nullptr || value->load() <= previous)
            {
                std::cerr << "Crossover sanitizer failed\n";
                return 10;
            }
            previous = value->load();
        }
    }

    std::cerr << "TEST 7 exclusive SOLO" << std::endl;
    {
        auto p = std::make_unique<PRISMVSTAudioProcessor>();
        // These established regression proofs deliberately exercise the protected 1.2 DSP path.
        setActual(*p, "roots_engine_mode", 0.0f);
        p->prepareToPlay(48000.0, 512);
        setActual(*p, PRISMVSTAudioProcessor::sectionId(1, "solo"), 1.0f);
        setActual(*p, PRISMVSTAudioProcessor::sectionId(4, "solo"), 1.0f);

        if (p->getActiveSoloSection() != 4)
        {
            std::cerr << "Latest SOLO should take exclusive priority\n";
            return 12;
        }
        setActual(*p, PRISMVSTAudioProcessor::sectionId(4, "solo"), 0.0f);
        if (p->getActiveSoloSection() != 1)
        {
            std::cerr << "SOLO release should restore the remaining active selection\n";
            return 13;
        }
    }

    std::cerr << "TEST 8 retired coloration is sonically inert" << std::endl;
    {
        const auto measure = [](float onyx, bool silence, bool legacy)
        {
            auto p = std::make_unique<PRISMVSTAudioProcessor>();
            setActual(*p,"roots_engine_mode",legacy?0.0f:1.0f);
            p->prepareToPlay(48000.0,512);
            setActual(*p,PRISMVSTAudioProcessor::sectionId(4,"solo"),1.0f);
            setActual(*p,PRISMVSTAudioProcessor::sectionId(4,"onyx_pct"),onyx);
            for(const auto* color:{"color_dynamic","onyx_sparkle","onyx_shine","onyx_smooth","onyx_tape"})
                setActual(*p,PRISMVSTAudioProcessor::bandTerritoryControlId(4,color),onyx);
            juce::AudioBuffer<float> b(2, 512);
            juce::MidiBuffer midi;
            for (int block = 0; block < 24; ++block)
            {
                fillTone(b, 1000.0f, silence ? 0.0f : 0.35f,
                         48000.0, (int64_t)block * 512);
                p->processBlock(b, midi);
            }
            return rms(b);
        };

        for(bool legacy:{false,true}){
            const double dry=measure(0.f,false,legacy);
            const double retired=measure(100.f,false,legacy);
            const double silence=measure(100.f,true,legacy);
            if(dry<0.005||std::abs(retired-dry)>1e-8||silence>1e-7){
                std::cerr<<"Retired COLOR parameter changed the output or silence\n";
                return 14;
            }
        }
    }

    // Master projection follows the post-band stereo sum and leaves per-band routing intact.
    {
        auto p=std::make_unique<PRISMVSTAudioProcessor>();
        const auto master="master_output_domain";
        const auto domain=PRISMVSTAudioProcessor::bandTerritoryControlId(0,"domain");
        setActual(*p,domain,2.f);
        p->prepareToPlay(48000,512);
        juce::AudioBuffer<float> audio(2,512);
        juce::MidiBuffer midi;
        const auto verify=[&](int mode,float expectedL,float expectedR){
            setActual(*p,master,(float)mode);
            audio.clear();
            for(int i=0;i<512;++i){
                audio.setSample(0,i,.3f);audio.setSample(1,i,.1f);
            }
            p->processBlock(audio,midi);
            return std::abs(audio.getSample(0,511)-expectedL)<1e-5f
                &&std::abs(audio.getSample(1,511)-expectedR)<1e-5f;
        };
        if(!verify(0,.3f,.1f)||!verify(1,.2f,.2f)||!verify(2,.1f,-.1f)
            ||!verify(0,.3f,.1f)||p->apvts.getRawParameterValue(domain)->load()!=2.f){
            std::cerr<<"Master output projection or per-band domain independence failed\n";
            return 74;
        }
    }

    // The selected analyzer domain is taken from the actual output samples.
    {
        auto p=std::make_unique<PRISMVSTAudioProcessor>();
        if(p->wantsInputAnalysis()){
            std::cerr<<"R12.2: output projection gate must run with the default processed tap\n";
            return 73;
        }
        p->prepareToPlay(48000,512);
        juce::AudioBuffer<float> audio(2,512);
        juce::MidiBuffer midi;
        int sample=0;
        const auto measure=[&](int domain){
            p->setAnalyzerDomain(domain);
            for(int block=0;block<32;++block){
                for(int i=0;i<512;++i){
                    const float x=0.25f*std::sin(2.0*juce::MathConstants<double>::pi*
                        1000.0*sample++/48000.0);
                    audio.setSample(0,i,x);audio.setSample(1,i,-x);
                }
                p->processBlock(audio,midi);
                juce::Thread::sleep(2);
            }
            for(int i=0;i<50&&p->getAnalyzerDomain()!=domain;++i)juce::Thread::sleep(2);
            std::array<float,PRISMVSTAudioProcessor::labBars> bars{},peaks{};
            p->copyPrismLabBars(bars,peaks);
            return *std::max_element(bars.begin(),bars.end());
        };
        const auto side=measure(2);
        const auto mid=measure(1);
        if(side<-24.f||mid>-100.f||p->getAnalyzerDomain()!=1){
            std::cerr<<"1.0.7.9 output analyzer domain mismatch: "<<side<<" / "<<mid<<"\n";
            return 73;
        }
    }

    // Exact R3 factory layouts migrate. Edited frequencies and removed slots recall as saved.
    {
        using namespace scalpel::bands;
        constexpr std::array<double,14> withdrawn{
            20.,50.,65.,125.,160.,315.,400.,800.,1000.,2500.,3150.,8000.,10000.,20000.
        };
        auto source=std::make_unique<PRISMVSTAudioProcessor>();
        auto target=std::make_unique<PRISMVSTAudioProcessor>();
        std::cerr<<"MAGNET STATE: fresh factory\n";
        const auto fresh=source->magneticBandModel();
        for(int i=0;i<count-1;++i)
            if(fresh.link(i,Anchor::right).band!=i+1||fresh.link(i+1,Anchor::left).band!=i)return 71;
        Model old;
        for(int i=0;i<count;++i){
            old.bands[(size_t)i].left=withdrawn[(size_t)(2*i)];
            old.bands[(size_t)i].right=withdrawn[(size_t)(2*i+1)];
        }
        const auto recall=[&](const Model& model,bool legacy=true){
            source->setMagneticBandModel(model);
            juce::MemoryBlock data;
            source->getStateInformation(data);
            if(legacy){auto xml=juce::AudioProcessor::getXmlFromBinary(data.getData(),(int)data.getSize());
                xml->removeAttribute("magneticFactoryLinks");juce::AudioProcessor::copyXmlToBinary(*xml,data);}
            target->setStateInformation(data.getData(),(int)data.getSize());
            return target->magneticBandModel();
        };
        std::cerr<<"MAGNET STATE: legacy migration\n";
        const auto factory=recall(old);
        if(factory.bands[0].right!=60.0||factory.bands[1].left!=60.0)return 71;
        for(int i=0;i<count-1;++i)if(factory.link(i,Anchor::right).band!=i+1)return 71;
        std::cerr<<"MAGNET STATE: intentional legacy unlink\n";
        const auto intentional=recall(Model{},false);
        if(intentional.link(0,Anchor::right).band!=-1)return 71;
        auto orphan=Model::linkedFactory();orphan.unlink(1,Anchor::right);
        source->setMagneticBandModel(orphan);
        juce::MemoryBlock partial;source->getStateInformation(partial);
        auto partialXml=juce::AudioProcessor::getXmlFromBinary(partial.getData(),(int)partial.getSize());
        partialXml->setAttribute("magneticFactoryLinks",1);
        juce::AudioProcessor::copyXmlToBinary(*partialXml,partial);
        target->setStateInformation(partial.getData(),(int)partial.getSize());
        std::cerr<<"MAGNET STATE: orphan recovery\n";
        const auto fixed=target->magneticBandModel();
        if(fixed.link(1,Anchor::right).band!=2||fixed.link(2,Anchor::left).band!=1
           ||fixed.bands[1].right!=120.||fixed.bands[2].left!=120.)return 73;
        // A schema-2 explicitly unlinked saved layout is not overwritten.
        if(recall(orphan,false).link(1,Anchor::right).band!=-1)return 74;
        std::cerr<<"MAGNET STATE: explicit release recall\n";
        auto released=Model::linkedFactory();
        if(!released.releaseMagnet(4,Anchor::right)){std::cerr<<"release command rejected\n";return 75;}
        const auto remembered=recall(released,false);
        if(!remembered.isReleased(4,Anchor::right)||remembered.link(4,Anchor::right).band>=0){
            std::cerr<<"release recall: left="<<remembered.bands[4].released[1]<<" right="<<remembered.bands[5].released[0]
                     <<" link="<<remembered.link(4,Anchor::right).band<<" hz="<<remembered.bands[4].right<<"/"<<remembered.bands[5].left<<"\n";return 75;
        }
        std::cerr<<"MAGNET STATE: removed-band provenance recall\n";
        auto removed=Model::linkedFactory();removed.remove(5);
        if(!removed.moveMagnet(4,Anchor::right,6000.)){std::cerr<<"pre-recall contact rejected\n";return 76;}
        if(removed.bands[5].former[0]!=4||removed.bands[5].former[1]!=6){std::cerr<<"remove operation lost provenance\n";return 76;}
        source->setMagneticBandModel(removed);
        const auto liveRemoved=source->magneticBandModel();
        if(liveRemoved.bands[5].former[0]!=4||liveRemoved.bands[5].former[1]!=6||liveRemoved.bands[5].present){
            std::cerr<<"live commit lost provenance: "<<liveRemoved.bands[5].former[0]<<"/"<<liveRemoved.bands[5].former[1]
                     <<" present="<<liveRemoved.bands[5].present<<" seam="<<liveRemoved.bands[4].right<<"/"<<liveRemoved.bands[6].left
                     <<" link="<<liveRemoved.link(4,Anchor::right).band<<"\n";return 76;
        }
        juce::MemoryBlock removedData;source->getStateInformation(removedData);
        const auto removedXml=juce::AudioProcessor::getXmlFromBinary(removedData.getData(),(int)removedData.getSize());
        if(!removedXml||removedXml->getIntAttribute("magnetFormer10",-1)!=4||removedXml->getIntAttribute("magnetFormer11",-1)!=6){
            std::cerr<<"serialized XML lost removed provenance\n";return 76;
        }
        target->setStateInformation(removedData.getData(),(int)removedData.getSize());
        auto recalledRemoved=target->magneticBandModel();
        if(recalledRemoved.bands[5].former[0]!=4||recalledRemoved.bands[5].former[1]!=6){
            std::cerr<<"former neighbor IDs "<<recalledRemoved.bands[5].former[0]<<"/"<<recalledRemoved.bands[5].former[1]
                     <<" present="<<recalledRemoved.bands[5].present<<" seam="<<recalledRemoved.bands[4].right<<"/"<<recalledRemoved.bands[6].left
                     <<" link="<<recalledRemoved.link(4,Anchor::right).band<<"\n";
            const auto previousPrecision=std::cerr.precision(17);
            for(int b=0;b<count;++b){
                const auto raw=[&](const juce::String& id){return target->apvts.getRawParameterValue(id)->load();};
                std::cerr<<"raw band "<<b<<" present="<<raw(PRISMVSTAudioProcessor::bandTerritoryControlId(b,"present"))
                         <<" Hz="<<raw(PRISMVSTAudioProcessor::bandNodeId(2*b,"hz"))<<"/"<<raw(PRISMVSTAudioProcessor::bandNodeId(2*b+1,"hz"))
                         <<" links="<<raw(PRISMVSTAudioProcessor::bandTerritoryControlId(b,"left_link"))<<"/"<<raw(PRISMVSTAudioProcessor::bandTerritoryControlId(b,"right_link"))<<" domain="<<raw(PRISMVSTAudioProcessor::bandTerritoryControlId(b,"domain"))<<"\n";
            }
            std::cerr.precision(previousPrecision);
            return 76;
        }
        if(!recalledRemoved.restore(5)||recalledRemoved.link(4,Anchor::right).band!=5
           ||recalledRemoved.link(5,Anchor::right).band!=6){
            std::cerr<<"restore failed, present="<<recalledRemoved.bands[5].present<<" stored Hz="<<recalledRemoved.bands[5].left<<"/"<<recalledRemoved.bands[5].right
                     <<" links="<<recalledRemoved.link(4,Anchor::right).band<<"/"<<recalledRemoved.link(5,Anchor::right).band<<"\n";return 76;
        }
        std::cerr<<"MAGNET STATE: edited removed-slot round trip\n";
        old.bands[0].right=52.0;
        old.remove(2);
        const auto edited=recall(old);
        if(edited.bands[0].right!=52.0||edited.bands[2].present){std::cerr<<"edited recall: "<<edited.bands[0].right<<" present="<<edited.bands[2].present<<"\n";return 72;}
        std::cerr<<"MAGNET STATE: all migration and recall assertions PASS\n";
    }

    // Double-click reset actions route through these host-aware processor methods.
    // Resetting one BAND frequency cannot reset gain, SOLO or a neighboring boundary.
    {
        auto pOwner=std::make_unique<PRISMVSTAudioProcessor>(); auto& p=*pOwner;
        const auto value=[&](const juce::String& id) {
            if(const auto* v=p.apvts.getRawParameterValue(id))return v->load();
            return -999.0f;
        };
        const auto left=PRISMVSTAudioProcessor::bandNodeId(3,"hz");
        const auto sibling=PRISMVSTAudioProcessor::bandNodeId(2,"hz");
        const auto bandTerritoryGain=PRISMVSTAudioProcessor::bandTerritoryGainId(1);
        setActual(p,left,92.0f);setActual(p,sibling,65.0f);
        setActual(p,bandTerritoryGain,7.0f);
        if(!p.resetBandTerritoryBoundary(3)||std::abs(value(left)-120.0f)>0.02f
            ||std::abs(value(sibling)-65.0f)>0.02f
            ||std::abs(value(bandTerritoryGain)-7.0f)>0.02f
            ||p.resetBandTerritoryBoundary(-1)||p.resetBandTerritoryBoundary(14)){
            std::cerr<<"ROOT boundary double-click reset failed\n";return 21;
        }
        const auto id=[](int bandOrdinal,int slot,const char* name) {
            return PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,name);
        };
        setActual(p,id(1,2,"on"),1.0f);
        setActual(p,id(1,2,"hz"),1470.0f);
        setActual(p,id(1,2,"depth"),14.0f);
        setActual(p,id(1,2,"q"),9.0f);
        setActual(p,id(1,2,"threshold"),-45.0f);
        setActual(p,id(1,2,"dynamic"),1.0f);
        setActual(p,id(1,2,"domain"),2.0f);
        setActual(p,id(1,1,"depth"),5.0f);
        // Third CARVE slot resets to its own log-spaced position, not BAND centre.
        const float midpoint=(float)std::exp(std::log(65.0)+
            (3.0/5.0)*std::log(120.0/65.0));
        if(!p.resetCarveNode(1,2)
            ||std::abs(value(id(1,2,"hz"))-midpoint)>0.1f
            ||std::abs(value(id(1,2,"depth")))>0.001f
            ||std::abs(value(id(1,2,"q"))-surgery::precision::defaultCarveQ)>0.001f
            ||std::abs(value(id(1,2,"threshold"))+24.0f)>0.11f
            ||value(id(1,2,"dynamic"))>0.5f
            ||value(id(1,2,"domain"))>0.5f
            ||value(id(1,2,"on"))<0.5f
            ||std::abs(value(id(1,1,"depth"))-5.0f)>0.02f
            ||p.resetCarveNode(7,0)||p.resetCarveNode(0,-1)){
            std::cerr<<"CARVE node double-click neutral reset failed\n";return 22;
        }
    }
    std::cout << "PRISM ROOTS PROTO 001 legacy DSP compatibility tests passed\n";
    if(!runQualityTests())return 70;
    return 0;
}

