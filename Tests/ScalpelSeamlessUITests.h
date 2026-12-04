#pragma once
#include "../Source/RootsEditor.h"
#include <iostream>
#include <cmath>

inline bool verifyScalpelSeamlessUI(){
    const auto fail=[](int line){std::cerr<<"Seamless native UI failure at "<<line<<'\n';return false;};
    PRISMVSTAudioProcessor p;p.prepareToPlay(48000,512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* rack=dynamic_cast<BandsEditor*>(editor.get());
    BandsGraph* graph=nullptr;
    for(auto* child:editor->getChildren())if(auto* g=dynamic_cast<BandsGraph*>(child))graph=g;
    if(!rack||!graph)return fail(__LINE__);
    std::array<float,PRISMVSTAudioProcessor::labBars> values{},peaks{};
    values.fill(-18.f);peaks.fill(-12.f);
    scalpel::analysis::AnalyzerFrameContext frame;
    frame.current=true;frame.validity=scalpel::analysis::RoutingValidity::settled;
    frame.routing=scalpel::analysis::RoutingContext::make(0,0,0,true,false,1);
    frame.layoutKnown=true;frame.layout=scalpel::analysis::AnalyzerLayout::from(p.magneticBandModel());
    graph->updateAnalyzer(values,peaks,0,&frame);
    if(std::abs(graph->spectralMetrics().loudestDb+18.f)>.01f)return fail(__LINE__);
    auto* solo=p.apvts.getParameter(PRISMVSTAudioProcessor::bandTerritorySoloId(2));
    if(!solo)return fail(__LINE__);
    solo->setValueNotifyingHost(1.f);
    graph->updateAnalyzer(values,peaks,0,&frame); // worker still has the old route
    if(std::abs(graph->spectralMetrics().loudestDb+18.f)>.01f)return fail(__LINE__);
    frame.routing=scalpel::analysis::RoutingContext::make(0,0,4,true,false,1);
    values.fill(-42.f);
    graph->updateAnalyzer(values,peaks,0,&frame);
    const float handoff=graph->spectralMetrics().loudestDb;
    if(!(handoff< -18.f&&handoff> -42.f))return fail(__LINE__);
    for(int i=0;i<4;++i)graph->updateAnalyzer(values,peaks,0,&frame);
    if(std::abs(graph->spectralMetrics().loudestDb+42.f)>.01f)return fail(__LINE__);
    auto layout=p.magneticBandModel();layout.moveAnchor(2,scalpel::bands::Anchor::right,260.);
    p.setMagneticBandModel(layout);
    frame.validity=scalpel::analysis::RoutingValidity::mixed;frame.continuousLayoutMotion=true;
    frame.layoutKnown=false;values.fill(-10.f);
    graph->updateAnalyzer(values,peaks,0,&frame);
    if(std::abs(graph->spectralMetrics().loudestDb+10.f)>.01f)return fail(__LINE__);
    frame.continuousLayoutMotion=false;values.fill(-2.f);
    graph->updateAnalyzer(values,peaks,0,&frame);
    if(std::abs(graph->spectralMetrics().loudestDb+10.f)>.01f)return fail(__LINE__);
    solo->setValueNotifyingHost(0.f);graph->updateAnalyzer(values,peaks,0,&frame);
    if(std::abs(graph->spectralMetrics().loudestDb+10.f)>.01f)return fail(__LINE__);
    frame.validity=scalpel::analysis::RoutingValidity::settled;frame.layoutKnown=true;
    frame.layout=scalpel::analysis::AnalyzerLayout::from(p.magneticBandModel());
    frame.routing=scalpel::analysis::RoutingContext::make(0,0,0,true,false,2);
    values.fill(-30.f);
    for(int i=0;i<4;++i)graph->updateAnalyzer(values,peaks,0,&frame);
    if(std::abs(graph->spectralMetrics().loudestDb+30.f)>.01f)return fail(__LINE__);
    // Rapid native resize must reuse the warm background raster; child
    // geometry follows immediately and the settled paint restores resolution.
    editor->createComponentSnapshot(editor->getLocalBounds());
    const auto warm=rack->backgroundRasterSize();
    for(int i=0;i<10;++i){
        editor->setSize(896+96*i,524+int(std::round(96.*i/scalpel::omnis::editorAspect)));
        editor->createComponentSnapshot(editor->getLocalBounds());
        if(rack->backgroundRasterSize()!=warm)return fail(__LINE__);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(140);
    editor->createComponentSnapshot(editor->getLocalBounds());
    if(rack->backgroundRasterSize()==warm)return fail(__LINE__);
    std::cout<<"PASS seamless native UI: held trace, SOLO/full handoff, live geometry trace, rejected mixed route, resize raster reuse and settled refresh\n";
    return true;
}
