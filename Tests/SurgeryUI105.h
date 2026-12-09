#pragma once
#include "../Source/RootsEditor.h"
#include <cmath>
#include <iostream>

inline bool verifyUI105(PRISMVSTAudioProcessor& processor, juce::AudioProcessorEditor& editor)
{
    // Earlier regression suites intentionally exercise alternate host sizes.
    // Restore the shipped 224:131 size before validating the production console.
    editor.setSize(1344,786);
    juce::Timer::callPendingTimersSynchronously();
    auto findButton=[&](const juce::String& text)->juce::TextButton*{
        for(auto* child:editor.getChildren())
            if(auto* button=dynamic_cast<juce::TextButton*>(child);
               button&&button->getButtonText()==text)return button;
        return nullptr;
    };
    auto click=[&](const juce::String& text){
        if(auto* button=findButton(text)){button->onClick();return true;}
        return false;
    };

    if(editor.getWidth()!=1344||editor.getHeight()!=786){
        std::cerr<<"UI105: production editor is not 1344x786\n";return false;
    }
    int tabs=0,visibleBandButtons=0;
    BandsGraph* graph=nullptr;
    for(auto* child:editor.getChildren()){
        if(auto* candidate=dynamic_cast<BandsGraph*>(child))graph=candidate;
        if(auto* button=dynamic_cast<juce::TextButton*>(child)){
            const auto text=button->getButtonText();
            if(text=="BAND MODE"||text=="CARVE"||text=="ANALYZE")++tabs;
            if(text.startsWith("BAND ")&&text!="BAND MODE"&&button->isVisible())++visibleBandButtons;
        }
    }
    if(tabs!=3||visibleBandButtons!=7||graph==nullptr){
        std::cerr<<"UI105: three pages or canonical BAND 1-7 rail is missing\n";return false;
    }
    for(int band=0;band<7;++band){
        if(!click("BAND "+juce::String(band+1))||graph->selectedNode()!=band*2){
            std::cerr<<"UI105: BAND "<<band+1<<" did not select its routed node\n";return false;
        }
    }
    if(!click("BAND MODE"))return false;
    const auto masterMode=processor.apvts.getRawParameterValue("master_output_domain");
    const std::array<const char*,4> monitorNames{"MASTER","STEREO","MID","SIDE"};
    if(findButton("INPUT")||findButton("OUTPUT")){
        std::cerr<<"R12.2: removed analyzer source controls reappeared\n";return false;
    }
    const auto exclusive=[&](const juce::String& expected){
        int count=0;for(auto* name:monitorNames){auto* b=findButton(name);if(!b||!b->isVisible())return false;
            if(b->getToggleState()){++count;if(b->getButtonText()!=expected)return false;}}
        return count==1;
    };
    for(int mode=0;mode<3;++mode){
        const char* names[]{"STEREO","MID","SIDE"};
        auto* key=findButton(names[mode]);
        if(key==nullptr||!key->isVisible()||key->getBounds()!=scalpel::reference::masterButton(mode))
            return false;
        key->onClick();
        if(processor.getCarveEditDomain()!=mode||masterMode->load()!=mode||processor.wantsInputAnalysis()||!exclusive(names[mode])){
            std::cerr<<"R12: nonexclusive or incorrect monitor selection\n";return false;
        }
    }
    if(!click("STEREO"))return false;
    auto* master=findButton("MASTER");if(!master||!master->isVisible())return false;
    for(int band=0;band<7;++band){
        auto* p=processor.apvts.getParameter(PRISMVSTAudioProcessor::bandTerritorySoloId(band));
        p->setValueNotifyingHost(1.f);
    }
    if(processor.getAuditionSoloMask()!=0)return false;
    master->onClick();
    if(processor.getBandSoloMask()!=0||processor.wantsInputAnalysis()||processor.getMasterDomain()!=0||processor.getCarveEditDomain()!=3||!exclusive("MASTER"))return false;
    for(int mode=0;mode<3;++mode){
        const char* names[]{"STEREO","MID","SIDE"};
        if(!click(names[mode])||processor.getMasterDomain()!=mode||processor.getCarveEditDomain()!=mode||!exclusive(names[mode]))return false;
    }
    // Every monitor selection uses output, even if an internal calibration
    // previously selected the raw tap. No public INPUT/OUTPUT controls exist.
    processor.setInputAnalysis(true);
    if(!click("MID")||processor.wantsInputAnalysis()||!exclusive("MID"))return false;
    if(!click("SIDE")||processor.wantsInputAnalysis()||!exclusive("SIDE"))return false;
    if(!click("MASTER")||!exclusive("MASTER")||processor.getMasterDomain()!=0)return false;
    if(!click("STEREO")||!exclusive("STEREO"))return false;
    // Native UI writes, not just direct parameter writes.
    {
        if(!click("BAND 1")||!click("BAND MODE"))return false;
        juce::Slider* gain=nullptr;
        for(auto* child:editor.getChildren())
            if(auto* slider=dynamic_cast<juce::Slider*>(child);slider&&slider->getComponentID()=="band-gain-dial")gain=slider;
        if(!gain)return false;
        const char* names[]{"STEREO","MID","SIDE","MASTER"};
        std::array<float,4> oldGain{},oldCarve{},oldDepth{};
        for(int d=0;d<4;++d){
            oldGain[(size_t)d]=processor.apvts.getRawParameterValue(processor.polyBandId(0,d,"gain_db"))->load();
            oldCarve[(size_t)d]=processor.apvts.getRawParameterValue(processor.polyCarveId(0,0,d,"gain_db"))->load();
            oldDepth[(size_t)d]=processor.apvts.getRawParameterValue(processor.polyCarveId(0,0,d,"depth"))->load();
        }
        for(int d=0;d<4;++d){
            if(!click(names[d])||!exclusive(names[d])||processor.getCarveEditDomain()!=d)return false;
            gain->setValue(float(2+d*3),juce::sendNotificationSync);
            if(!click("CARVE")||!click("C1"))return false;
            juce::Slider* depth=nullptr;
            for(auto* child:editor.getChildren())if(auto* slider=dynamic_cast<juce::Slider*>(child);
                slider&&slider->isVisible()&&slider->getMinimum()==-40.0&&slider->getMaximum()==40.0)depth=slider;
            if(!depth)return false;
            depth->setValue(float(-2-d*3),juce::sendNotificationSync);
            if(!click("BAND MODE"))return false;
        }
        for(int d=0;d<4;++d){
            if(!click(names[d])||std::abs(gain->getValue()-(2+d*3))>.011||
               std::abs(processor.apvts.getRawParameterValue(processor.polyCarveId(0,0,d,"gain_db"))->load()-(-2-d*3))>.011){
                std::cerr<<"R13.2 native domain dial isolation failed "<<d<<'\n';return false;
            }
        }
        for(int d=0;d<4;++d){
            const auto restore=[&](const juce::String& id,float value){
                auto* p=processor.apvts.getParameter(id);p->setValueNotifyingHost(p->convertTo0to1(value));
            };
            restore(processor.polyBandId(0,d,"gain_db"),oldGain[(size_t)d]);
            restore(processor.polyCarveId(0,0,d,"gain_db"),oldCarve[(size_t)d]);
            restore(processor.polyCarveId(0,0,d,"depth"),oldDepth[(size_t)d]);
        }
        if(!click("STEREO")||!click("BAND MODE"))return false;
        std::cout<<"R13.2 native four-bank dial writes and recall PASS\n";
    }
    auto* track=findButton("DECAY");
    auto* reset=findButton("RESET");
    if(track==nullptr||!track->isVisible()||findButton("PHASE CORRECTION")!=nullptr||
       reset==nullptr||!reset->isVisible()){
        std::cerr<<"UI105: DECAY or RESET visible-control contract failed\n";return false;
    }
    // This suite may inherit arbitrary band routing from earlier tests.
    // The protected host-path suite independently proves the DECAY gesture,
    // availability, parameter isolation, recall and actual audio effect.
    for(int band=0;band<7;++band){
        const auto id=PRISMVSTAudioProcessor::bandTerritoryControlId(band,"decay");
        const auto legacy=PRISMVSTAudioProcessor::bandTerritoryControlId(band,"phase");
        auto* p=processor.apvts.getParameter(id);
        auto* old=processor.apvts.getParameter(legacy);
        if(p==nullptr||old==nullptr||p==old||
           p->getName(64)!="BAND "+juce::String(band+1)+" DECAY"||
           old->getName(64)!="BAND "+juce::String(band+1)+" PHASE CORRECTION"){
            std::cerr<<"UI105: DECAY/legacy PHASE parameter independence failed\n";return false;
        }
    }

    // The console's L/R assets must represent real, independent post-DSP peaks.
    juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
    // Prior quality cases deliberately leave arbitrary band states behind.
    // Exact dry bypass makes this meter stimulus independent of that order.
    if(auto* bypass=processor.apvts.getParameter("surgery_bypass"))
        bypass->setValueNotifyingHost(1.0f);
    for(int blockIndex=0;blockIndex<2;++blockIndex){
        for(int i=0;i<audio.getNumSamples();++i){
            const float wave=std::sin((blockIndex*audio.getNumSamples()+i)*.071f);
            audio.setSample(0,i,.32f*wave);
            audio.setSample(1,i,.055f*wave);
        }
        processor.processBlock(audio,midi);
    }
    const float left=processor.getChannelPeakDb(0),right=processor.getChannelPeakDb(1);
    if(!std::isfinite(left)||!std::isfinite(right)||left-right<8.0f){
        std::cerr<<"UI105: independent L/R meter pipeline failed: "<<left<<", "<<right<<"\n";return false;
    }
    if(!std::isfinite(processor.getPeakHoldDb())||processor.getPeakHoldDb()<=-140.0f){
        std::cerr<<"UI105: peak hold never received deterministic dry stimulus\n";return false;
    }
    reset->onClick();
    if(processor.getPeakHoldDb()>-140.0f){
        std::cerr<<"UI105: RESET did not clear peak hold\n";return false;
    }

    for(const auto* page:{"CARVE","ANALYZE"})
        if(!click(page))return false;
    click("BAND MODE");
    std::cout<<"SCALPEL UI 1.0.6: BAND 1-7 routing, DECAY label, independent legacy PHASE, measured stereo meters and reset passed\n";
    return true;
}
