#include "ScalpelCloudPrismaticaR12.h"
#include "ScalpelCloudMembraneR15.h"
#include "ScalpelTracePolicy.h"
#include "ScalpelCloudPremiumR07.h"
#include "ScalpelBasicR01.h"
#include "ScalpelIcePsiR05.h"
#include "ScalpelPsionicR04.h"
#include "RootsEditor.h"
#include "ScalpelLifecycleTrace.h"
#include "ScalpelLotusScreen.h"
#include "ExcaliburMagnetMotion.h"
#include "ScalpelCustomWheel.h"
#include <optional>
#include "RootsSpectrumColours.h"
#include "ScalpelOpticalLens.h"
#include "ScalpelXRayChroma.h"
#include "ScalpelUI105.h"
#include "ScalpelDbAxis.h"
#include "SurgerySpectralColours.h"
#include <BinaryData.h>
#include <cmath>
#include <numbers>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
float pval(const juce::AudioProcessorValueTreeState& ap,const juce::String& id) {
    if(const auto* v=ap.getRawParameterValue(id))return v->load();
    return 0.0f;
}
void change(PRISMVSTAudioProcessor& p,const juce::String& id,float val) {
    if(auto* param=p.apvts.getParameter(id)){
        const auto normalized=param->convertTo0to1(val);
        if(param->getValue()!=normalized)
            param->setValueNotifyingHost(normalized);
    }
}
juce::String hzText(float f) {
    if(f>=1000.0f)return juce::String(f/1000.0f,f>=10000?1:2)+"k";
    if(f<10.0f)return juce::String(f,2);
    return juce::String(juce::roundToInt(f));
}
juce::String pitchText(float hz){
    const auto p=surgery::spectrum::pitchAt(hz);
    return p.valid?juce::String(surgery::spectrum::noteNames[(size_t)p.note])+juce::String(p.octave):juce::String("--");
}
juce::Colour territory(int i){
    static constexpr unsigned hues[7]{
        0xFFE05246u,0xFFD99045u,0xFF6EAA78u,0xFF55BFCBu,
        0xFF425D9Bu,0xFF9A63B8u,0xFFD97A9Cu
    };
    return juce::Colour(hues[(size_t)juce::jlimit(0,6,i)]);
}
void rotary(juce::Slider& s,juce::String suffix,double resetValue) {
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);
    s.setMouseDragSensitivity(1200);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow,false,106,30);
    s.setColour(juce::Slider::textBoxTextColourId,scalpel::finish::ice);
    s.setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);
    s.setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
    s.setTextValueSuffix(suffix);
    s.setDoubleClickReturnValue(true,resetValue);
}
}
BandsGraph::BandsGraph(PRISMVSTAudioProcessor& owner):processor_(owner) {
    processor_.beginWeatherConsumer();
    bands_.fill(-144.0f);peaks_.fill(-144.0f);
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    bindCarveRepaints();
    peakReadouts_.fill(-144.f);
}
BandsGraph::~BandsGraph(){
    scalpel::lifecycle::trace("graph destructor begin",this);
    prepareForClose();
    processor_.endWeatherConsumer();
    scalpel::lifecycle::trace("graph destructor body complete",this);
}
void BandsGraph::cancelPresentation(bool powered) noexcept {
    // Snap without any repaint, screenshot, processor write or new GPU work.
    screenPowered_=powered;displayVisible_=powered?1.:0.;bootProgress_=-1.;
    shutdownFrame_={};shutdownCaptured_=false;opticalX_=opticalY_=0.f;
    visualPaintPending_=false;deferVisualPaint_=false;lastVisualPaintMs_=-1.;
}
void BandsGraph::prepareForClose(){
    if(closingVisual_)return;
    closingVisual_=true;onSelectNode=nullptr;onSelectCarve=nullptr;
    for(auto& attachment:carveRepaintAttachments_)attachment.reset();
    endBandGesture();endCarveGesture();
    shutdownFrame_={};signalFrame_={};staticFrame_={};responseOverlay_={};
    spectralHeat_={};weatherImage_={};mercuryMaterial_={};
    mercury3D_.reset();mercury3DImage_={};
}
void BandsGraph::endCarveGesture(){
    for(auto*& p:dragCarveParameters_){if(p)p->endChangeGesture();p=nullptr;}
    draggingCarve_=-1;dragCarveBand_=-1;dragCarveDomain_=-1;fineDragging_=false;
}
juce::Rectangle<float> BandsGraph::area() const {
    // 1.0.5 reserves a true utility bay for PEAK and independent L/R meters.
    // The spectrum remains logarithmic and interactive inside the left lens.
    const auto b=getLocalBounds().toFloat();
    (void)b;
    return scalpel::reference::plotLocal();
}
float BandsGraph::freqToX(float f) const {
    const auto r=area();
    return r.getX()+r.getWidth()*(float)prism::bands::visual::graphUnit(f);
}
float BandsGraph::xToFreq(float x)const {
    const auto r=area();
    return (float)prism::bands::visual::graphFrequency(
        juce::jlimit(0.0f,1.0f,(x-r.getX())/juce::jmax(1.0f,r.getWidth())));
}
float BandsGraph::param(int i,const char* suffix)const {
    return pval(processor_.apvts,PRISMVSTAudioProcessor::bandNodeId(i,suffix));
}
juce::Point<float> BandsGraph::boundaryPoint(int node,const scalpel::bands::Model& model) const {
    const auto graph=area();
    using scalpel::bands::Anchor;
    // A touching physical seam is ONE composite, independent of EQ domain.
    // magnet, with both logical anchors sharing the same native hit target.
    // Only unrelated close handles are packed to avoid overlap.
    constexpr float radius=10.f,spacing=20.f;
    const float lo=graph.getX()+radius,hi=graph.getRight()-radius;
    std::array<int,14> representative{},order{};
    std::array<float,14> positions{};
    int used=0;
    for(int i=0;i<14;++i){
        representative[(size_t)i]=i;
        if(!model.bands[(size_t)(i/2)].present)continue;
        const auto anchor=i%2?Anchor::right:Anchor::left;
        const auto neighbor=model.touchingNeighbor(i/2,anchor);
        const int partner=neighbor.band<0?i:neighbor.band*2+(neighbor.anchor==Anchor::right);
        const int key=std::min(i,partner);
        representative[(size_t)i]=key;
        if(key!=i)continue;
        order[(size_t)used++]=i;
        positions[(size_t)i]=freqToX((float)model.frequency(i/2,anchor));
    }
    std::sort(order.begin(),order.begin()+used,[&](int a,int b){
        return positions[(size_t)a]==positions[(size_t)b]?a<b:positions[(size_t)a]<positions[(size_t)b];
    });
    const float step=used>1?juce::jmin(spacing,(hi-lo)/(float)(used-1)):spacing;
    for(int i=0;i<used;++i){
        const auto k=(size_t)order[(size_t)i];
        const float lower=i==0?lo:positions[(size_t)order[(size_t)(i-1)]]+step;
        const float upper=hi-step*(float)(used-1-i);
        positions[k]=juce::jlimit(juce::jmin(lower,upper),upper,positions[k]);
    }
    const auto anchor=node%2?Anchor::right:Anchor::left;
    const float x=model.bands[(size_t)(node/2)].present?positions[(size_t)representative[(size_t)node]]:
        juce::jlimit(lo,hi,freqToX((float)model.frequency(node/2,anchor)));
    return {x,graph.getCentreY()};
}
int BandsGraph::hitNode(juce::Point<float> p,bool cycleCoincidentBand)const{
    float nearest=18.0f;
    const auto model=loadBandModel();
    std::array<float,prism::bands::v2::kNodes> distances{};
    for(int i=0;i<prism::bands::v2::kNodes;++i){
        if(!model.bands[(size_t)(i/2)].present){
            distances[(size_t)i]=100000.f;continue;
        }
        distances[(size_t)i]=p.getDistanceFrom(boundaryPoint(i,model));
        nearest=juce::jmin(nearest,distances[(size_t)i]);
    }
    if(nearest>=18.0f)return -1;
    std::array<bool,prism::bands::v2::kNodes> candidates{};
    for(int i=0;i<prism::bands::v2::kNodes;++i)
        candidates[(size_t)i]=distances[(size_t)i]<=nearest+1.25f;
    return surgery::ui::chooseBoundaryNode(candidates,selected_,
                                            cycleCoincidentBand);
}
scalpel::bands::Model BandsGraph::loadBandModel() const {
    return processor_.magneticBandModel();
}
void BandsGraph::storeBandModel(const scalpel::bands::Model& model){
    if(!model.valid())return;
    if(dragging_>=0||draggingInterior_>=0){
        for(int node=0;node<prism::bands::v2::kNodes;++node){
            const auto anchor=node%2==0?scalpel::bands::Anchor::left:scalpel::bands::Anchor::right;
            if(bandGestures_[(size_t)node]
                ||(float)model.frequency(node/2,anchor)==param(node,"hz"))continue;
            if(auto* parameter=processor_.apvts.getParameter(PRISMVSTAudioProcessor::bandNodeId(node,"hz"))){
                parameter->beginChangeGesture();
                bandGestures_[(size_t)node]=true;
            }
        }
    }
    processor_.setMagneticBandModel(model);
}
void BandsGraph::endBandGesture(){
    for(int node=0;node<prism::bands::v2::kNodes;++node){
        if(!bandGestures_[(size_t)node])continue;
        if(auto* parameter=processor_.apvts.getParameter(PRISMVSTAudioProcessor::bandNodeId(node,"hz")))
            parameter->endChangeGesture();
        bandGestures_[(size_t)node]=false;
    }
}
int BandsGraph::hitBandInterior(juce::Point<float> point) const {
    const auto graph=area();
    if(!graph.contains(point))return -1;
    const auto model=loadBandModel();
    const double hz=xToFreq(point.x);
    const int focused=selected_/2;
    const auto contains=[&](int bandOrdinal){
        const auto& band=model.bands[(size_t)bandOrdinal];
        return band.present&&hz>band.left&&hz<band.right;
    };
    if(contains(focused))return focused;
    for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)if(contains(bandOrdinal))return bandOrdinal;
    return -1;
}
double BandsGraph::snappedFrequency(double frequency,bool disableSnap,
                                    int movingBand,
                                    scalpel::bands::Anchor movingAnchor){
    if(disableSnap){snapTargetHz_=0.0;return frequency;}
    static constexpr double grid[]{20,40,80,160,315,630,1250,2500,5000,10000,20000};
    const auto model=loadBandModel();
    // An explicitly detached seam must escape the magnetic capture radius
    // without immediately snapping back to the same frequency.
    if(model.isReleased(movingBand,movingAnchor)){snapTargetHz_=0.;return frequency;}
    const auto seam=model.touchingNeighbor(movingBand,movingAnchor);
    const auto pixelDistance=[this,frequency](double candidate){
        return std::abs(freqToX((float)candidate)-freqToX((float)frequency));
    };
    if(seam.band<0&&snapTargetHz_>0.0&&pixelDistance(snapTargetHz_)<14.f){
        auto trial=model;
        if(trial.moveSeam(movingBand,movingAnchor,snapTargetHz_))
            return snapTargetHz_;
    }
    snapTargetHz_=0.0;
    double nearest=frequency;
    float distance=8.f;
    const auto consider=[&](double candidate){
        const float pixels=pixelDistance(candidate);
        if(pixels>=distance)return;
        auto trial=model;
        if(!trial.moveSeam(movingBand,movingAnchor,candidate))return;
        distance=pixels;
        nearest=candidate;
        snapTargetHz_=candidate;
    };
    if(seam.band<0){
        const auto opposite=movingAnchor==scalpel::bands::Anchor::left?
            scalpel::bands::Anchor::right:scalpel::bands::Anchor::left;
        for(int bandOrdinal=0;bandOrdinal<scalpel::bands::count;++bandOrdinal){
            if(bandOrdinal==movingBand||!model.bands[(size_t)bandOrdinal].present
                ||model.link(bandOrdinal,opposite).band>=0)continue;
            consider(model.frequency(bandOrdinal,opposite));
        }
    }
    for(const double value:grid)consider(value);
    return nearest;
}
juce::Colour BandsGraph::colour(int bandOrdinal) const {
    const auto id="surgery_root"+juce::String(bandOrdinal+1)+"_rgb";
    return juce::Colour(0xff000000u |
        (unsigned)juce::roundToInt(pval(processor_.apvts,id)));
}
void BandsGraph::requestVisualPaint(){
    if(closingVisual_)return;
    if(deferVisualPaint_)visualPaintPending_=true;
    else repaint();
}
void BandsGraph::endVisualFrame(double now){
    const bool limited=deferVisualPaint_;deferVisualPaint_=false;
    if(closingVisual_||!visualPaintPending_)return;
    if(limited&&lastVisualPaintMs_>=0.&&now-lastVisualPaintMs_<1000./30.-.25)return;
    visualPaintPending_=false;lastVisualPaintMs_=now;repaint();
}
void BandsGraph::updateAnalyzer(
    const std::array<float,PRISMVSTAudioProcessor::labBars>& values,
    const std::array<float,PRISMVSTAudioProcessor::labBars>& pk,int measuredDomain,
    const scalpel::analysis::AnalyzerFrameContext* context){
    // The production timer supplies the domain paired with these bars.
    // Legacy standalone graph fixtures may omit it.
    if(measuredDomain<0)measuredDomain=processor_.getAnalyzerDomain();
    const std::array<float,7> options{pval(processor_.apvts,"aura_color"),pval(processor_.apvts,"analyzer_depth"),pval(processor_.apvts,"analyzer_slope"),pval(processor_.apvts,"analyze_trace_morph"),pval(processor_.apvts,"analyze_display_range"),pval(processor_.apvts,"analyze_custom_rgb"),pval(processor_.apvts,"orca_resonance")};
    if(options!=paintOptions_){paintOptions_=options;mercuryPaintCount_=0;requestVisualPaint();}
    const unsigned soloMask=processor_.getAuditionSoloMask();
    if(lastSoloGraphMask_!=soloMask){
        lastSoloGraphMask_=soloMask;
        routingBlendRemaining_=.060;
        // Live SOLO clipping changes immediately, but the last genuine trace
        // remains visible until a correctly routed worker frame is available.
        mercuryPaintCount_=0;requestVisualPaint();
    }
    const double sacredNow=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const float sacredDt=sacredLastTick_<0 ? 1.f/60.f : float(std::clamp(sacredNow-sacredLastTick_,0.,.25));
    sacredLastTick_=sacredNow;
    if(frozen_){sacredGate_.tick(sacredNow,true,false,0,0,0,0.,{});return;}
    const auto liveLayout=scalpel::analysis::AnalyzerLayout::from(loadBandModel());
    if(context&&(!scalpel::analysis::analyzerDisplayCompatible(*context,soloMask)||
        (soloMask!=0&&!context->continuousLayoutMotion&&
            (!context->layoutKnown||context->layout!=liveLayout)))){
        // A routing transition may hold a historical display frame; it never
        // resets the waveform/material or promotes mixed data to measurements.
        sacredGate_.tick(sacredNow,false,false,0,0,0,0.,{});
        if(!context->current || sacredNow-context->publicationSeconds>sacredGate_.timeoutSeconds){
            sacredState_.advance({}, {}, sacredDt);
            sacredPrepared_.prepare(sacredState_);
            if(opticalMode_==1)requestVisualPaint();
        }
        return;
    }
    const bool measuredInput=context&&context->routing.input();
    if(displayDomain_!=measuredDomain||displayInput_!=measuredInput){
        displayDomain_=measuredDomain;displayInput_=measuredInput;
        routingBlendRemaining_=.060;
        requestVisualPaint();
    }
    displayTraceSoloMask_=soloMask;
    displayTraceLayout_=context&&context->layoutKnown?context->layout:liveLayout;
    displayTraceLayoutKnown_=true;
    bool peakChanged=false;
    for(int bandOrdinal=0;bandOrdinal<surgery::kBandTerritories;++bandOrdinal){
        const auto peak=juce::roundToInt(processor_.getHeldBandPeakDb(bandOrdinal)*10.0f)*0.1f;
        auto& shown=peakReadouts_[(size_t)bandOrdinal];
        peakChanged|=shown!=peak;
        shown=peak;
    }

    // Analyzer worker owns the FFT. Only 256 display values arrive here.
    // Message-thread smoothing is fast-attack with calibrated decay; never
    // change the underlying audio or the diagnostic measurement data.
    const auto previous=bands_;
    const auto previousPeaks=peaks_;
    if(routingBlendRemaining_>0.0){
        const float mix=(float)std::min(1.0,(1.0/60.0)/routingBlendRemaining_);
        spectrumEnvelope_.blendTo(values,mix);
        for(size_t i=0;i<peaks_.size();++i)peaks_[i]+=mix*(pk[i]-peaks_[i]);
        routingBlendRemaining_=std::max(0.0,routingBlendRemaining_-1.0/60.0);
        bands_=spectrumEnvelope_.frame();temporalInput_=bands_;
    }else{
        spectrumEnvelope_.update(values,1.0/60.0,pval(processor_.apvts,"aura_memory"));
        bands_=spectrumEnvelope_.frame();peaks_=pk;temporalInput_=values;
    }
    std::array<float,97> hit{}, resonance{};
    for(size_t k=0;k<hit.size();++k){
        const float p=float(k)*float(values.size()-1)/96.f;
        const auto j=static_cast<size_t>(p);
        const float db=std::lerp(values[j],values[std::min(j+1,values.size()-1)],p-float(j));
        resonance[k]=scalpel::sacred::unit((db+60.f)/60.f);
        hit[k]=scalpel::sacred::unit(4.f*(resonance[k]-sacredPrior_[k]));
    }
    sacredPrior_=resonance;
    if(context){
        const auto revision=context->routing.revision();
        if(revision!=sacredRoutingRevision_){sacredGate_.active=false;sacredRoutingRevision_=revision;}
        const bool settled=context->current && context->validity==scalpel::analysis::RoutingValidity::settled;
        const auto optical=sacredGate_.tick(sacredNow,false,settled,context->epoch,context->first,measuredDomain,context->publicationSeconds,resonance);
        sacredState_.advance(optical.hit,optical.resonance,sacredDt);
    }else sacredState_.advance(hit,resonance,1.f/60.f);
    sacredPrepared_.prepare(sacredState_);
    if(opticalMode_==1)requestVisualPaint();
    // Retain 60 Hz decay semantics; settled/unchanged frames need no paint.
    auto dynamics=processor_.getBandDynamics(selected_/2);
    for(auto& value:dynamics)value=std::round(10.f*value)*0.1f;
    const bool dynamicsChanged=dynamics!=dynamicsReadout_;
    dynamicsReadout_=dynamics;
    if(previous!=bands_||previousPeaks!=peaks_||peakChanged||dynamicsChanged)requestVisualPaint();
}
void BandsGraph::updateReactiveMaterial(const std::array<float,PRISMVSTAudioProcessor::labBars>& bars,
    const scalpel::analysis::AnalyzerFrameContext& context,bool selected,bool reduced){
    const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    // A drag is a visual hold, not a request to replace the chemistry.
    const bool moving=dragging_>=0||draggingInterior_>=0;
    const bool fresh=!moving&&context.current&&context.layoutKnown&&context.validity==scalpel::analysis::RoutingValidity::settled
        &&context.routing.soloMask()==processor_.getAuditionSoloMask()&&context.layout==scalpel::analysis::AnalyzerLayout::from(loadBandModel())
        &&now>=context.publicationSeconds&&now-context.publicationSeconds<=.25;
    if(reactiveMaterial_.update(bars,context,selected,frozen_,fresh,reduced,now)&&selected&&!frozen_){
        mercuryPaintCount_=0;requestVisualPaint();
    }
}
void BandsGraph::updatePhantomMotion(const std::array<float,PRISMVSTAudioProcessor::labBars>& bars,
    const scalpel::analysis::AnalyzerFrameContext& context,bool selected,bool reduced,float transient){
    const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const bool fresh=context.current&&context.layoutKnown&&context.validity==scalpel::analysis::RoutingValidity::settled
        &&context.routing.soloMask()==processor_.getAuditionSoloMask()&&context.layout==scalpel::analysis::AnalyzerLayout::from(loadBandModel())
        &&now>=context.publicationSeconds&&now-context.publicationSeconds<=.25;
    if(phantomMotion_.update(bars,selected,frozen_,reduced,fresh,context.epoch,context.routing.token,now,transient)){
        if(selected&&!frozen_){mercuryPaintCount_=0;requestVisualPaint();}
    }
}
void BandsGraph::updateWeather(const surgery::weather::Snapshot* snapshot,double elapsed,bool active,bool reduced,double memory,int style){
    style=style>0?7:0; // All retained legacy values resolve to Standard+.
    if(bloodActive_)mercuryElapsed_=elapsed;
    const bool visible=active&&style>0;
    const bool changed=visible!=weatherActive_||style!=weatherStyle_;
    weatherActive_=visible;
    // Off gates visibility immediately. Freeze keeps simulation and mode held.
    if(!visible&&changed)requestVisualPaint();
    if(frozen_)return;
    const auto companion=scalpel::optics::resolveCompanion(false,pval(processor_.apvts,"aura_color")>=.5f,bloodActive_,opticalMode_);
    // No live material reads the retired blood/anatomy fields. In particular
    // CLOUD must not run unused simulation or request extra frame repaints.
    if(changed){heatValid_=false;weatherStyle_=style;weatherField_.clear();requestVisualPaint();}
    if(!active){
        weatherInterpretation_.update(elapsed,memory,true);
        // BLACK BLOOD has already advanced from the held FFT above.
        return;
    }
    if(snapshot)weatherInterpretation_.accept(*snapshot);
    auto key=[](const surgery::weather::Meaning& f){return std::array<float,16>{f.bass,f.centroid,f.flux,f.width,f.rate,f.density,f.level,f.storm,f.flash,f.flashPosition,f.musicEnergy[0],f.musicEnergy[1],f.musicEnergy[2],f.musicEnergy[3],f.rms,f.crest};};
    const auto previous=key(weatherInterpretation_.state());const auto previousPhase=visualPhase_;
    const auto& meaning=weatherInterpretation_.update(elapsed,memory,reduced);
    if(visible||bloodActive_||companion.selected==1)
        visualPhase_=std::fmod(visualPhase_+(float)(std::clamp(elapsed,0.,.25)*
            meaning.level*(reduced?.035:1.)),64.f);
    if(!visible){
        if((bloodActive_||companion.selected==1||companion.selected==3)&&(changed||previous!=key(meaning)||previousPhase!=visualPhase_))requestVisualPaint();
        return;
    }
    const bool fieldChanged=style==1&&weatherField_.update(weatherInterpretation_,elapsed,memory,reduced,false);
    if(!changed&&!fieldChanged&&previous==key(meaning)&&previousPhase==visualPhase_)return;
    {
        juce::Image::BitmapData pixels(weatherImage_,juce::Image::BitmapData::writeOnly);
        const auto& field=weatherField_.pixels();
        for(int y=0;y<64;++y)for(int x=0;x<128;++x){const auto c=surgery::visual::style(style,meaning,visualPhase_,x/127.f,y/63.f,field[(size_t)(y*128+x)]);pixels.setPixelColour(x,y,juce::Colour(c.r,c.g,c.b));}
    }
    requestVisualPaint();
}
void BandsGraph::bindCarveRepaints(){
    for(auto& attachment:carveRepaintAttachments_)attachment.reset();
    size_t index=0;
    const auto observe=[this,&index](const juce::String& id){
        if(auto* parameter=processor_.apvts.getParameter(id))
            carveRepaintAttachments_[index++]=std::make_unique<juce::ParameterAttachment>(
                *parameter,[this](float){if(!closingVisual_){responseOverlayValid_=false;repaint();}},nullptr);
    };
    for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
        for(int slot=0;slot<surgery::kSlots;++slot)
            for(const char* suffix:carveRepaintFields_)
                observe(processor_.editCarveId(bandOrdinal,slot,suffix));
        observe(PRISMVSTAudioProcessor::bandNodeId(bandOrdinal*2,"hz"));
        observe(PRISMVSTAudioProcessor::bandNodeId(bandOrdinal*2+1,"hz"));
        observe(processor_.editBandId(bandOrdinal,"gain_db"));
        observe(PRISMVSTAudioProcessor::bandMuteId(bandOrdinal));
        observe("surgery_root"+juce::String(bandOrdinal+1)+"_rgb");
        for(const auto* field:{"present","domain"})
            observe(PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,field));
        observe(processor_.editBandSwitchId(bandOrdinal,"on"));
        for(const auto* field:{"dynamics_mode","comp_offset","band_q"})
            observe(processor_.editBandId(bandOrdinal,field));
    }
}
void BandsGraph::selectNode(int i){
    const int target=juce::jlimit(0,prism::bands::v2::kNodes-1,i);
    if(target==selected_)return;
    const bool changedBandTerritory=selected_/2!=target/2;
    selected_=target;
    if(changedBandTerritory){
        dynamicsReadout_=processor_.getBandDynamics(selected_/2);
    }
    // BAND selection is visual focus only; SOLO membership stays independent.
    if(onSelectNode)onSelectNode(selected_);
    repaint();
}
bool BandsGraph::toggleBandMuteFromMenu(int bandOrdinal){
    if(bandOrdinal<0||bandOrdinal>=7||!loadBandModel().bands[(size_t)bandOrdinal].present)return false;
    const auto id=PRISMVSTAudioProcessor::bandMuteId(bandOrdinal);
    auto* parameter=processor_.apvts.getParameter(id);
    if(!parameter)return false;
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(pval(processor_.apvts,id)>=.5f?0.f:1.f);
    parameter->endChangeGesture();
    repaint();
    return true;
}
bool BandsGraph::setBandDomainFromMenu(int bandOrdinal,int domain){
    auto layout=loadBandModel();
    if(!layout.setDomain(bandOrdinal,static_cast<scalpel::bands::Domain>(domain)))return false;
    const auto id=PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"domain");
    auto* parameter=processor_.apvts.getParameter(id);
    if(!parameter)return false;
    parameter->beginChangeGesture();
    storeBandModel(layout);
    parameter->endChangeGesture();
    repaint();
    return (int)loadBandModel().bands[(size_t)bandOrdinal].domain==domain;
}
namespace {
constexpr int addMissingBandMenuBase=300;
bool restoreBandCandidate(scalpel::bands::Model& model,int slot,double graphHz){
    if(slot<0||slot>=scalpel::bands::count||model.bands[(size_t)slot].present)return false;
    // Respect explicit empty-graph placement; never move another band's
    // magnets just to satisfy a placement request.
    if(graphHz>0.){
        auto placed=model;
        if(placed.addAt(slot,graphHz,model.bands[(size_t)slot].domain)>=0&&placed.valid()){
            model=placed;return true;
        }
    }
    // Prefer original/nearest free territory. If the rail has closed,
    // the existing local restoration can reopen only remembered inner
    // seams, retaining the minimum widths and all unrelated geometry.
    return model.restoreInFreeGap(slot)||model.restore(slot);
}
}
bool BandsGraph::canRestoreBandFromMenu(int bandOrdinal,double graphHz) const{
    auto model=loadBandModel();
    return restoreBandCandidate(model,bandOrdinal,graphHz);
}
bool BandsGraph::restoreBandFromMenu(int bandOrdinal,double graphHz){
    auto model=loadBandModel();
    if(!restoreBandCandidate(model,bandOrdinal,graphHz))return false;
    storeBandModel(model);
    if(!loadBandModel().bands[(size_t)bandOrdinal].present)return false;
    selectNode(bandOrdinal*2);
    responseOverlayValid_=false;
    repaint();return true;
}
void BandsGraph::appendMissingBandMenu(juce::PopupMenu& menu,double graphHz) const{
    const auto model=loadBandModel();
    juce::PopupMenu missing;
    
    int count=0;
    for(int band=0;band<scalpel::bands::count;++band){
        if(model.bands[(size_t)band].present)continue;
        missing.addItem(addMissingBandMenuBase+band,"BAND "+juce::String(band+1),
                        canRestoreBandFromMenu(band,graphHz));
        ++count;
    }
    if(count>0)menu.addSubMenu("ADD BAND",missing);
}
void BandsGraph::showBandTerritoryMenu(int bandOrdinal,juce::Component& button){
    selectNode(juce::jlimit(0,6,bandOrdinal)*2);
    popup(&button);
}
void BandsGraph::paintStaticFrame(juce::Graphics& g) const {
    const auto full=getLocalBounds().toFloat(),r=area();
    scalpel::omnis::material(g,scalpel::omnis::analyzerInner.translated(-8,-150),scalpel::omnis::analyzerMaterial,9);
    g.setFont(scalpel::finish::font(14,false));
    g.setColour(scalpel::finish::text);
    // No inherited cyan spectrum title, old SONAR weather image or C1-C4
    // badges: the graph is a continuous, smoked-glass Scalpel lens.
    // Frequency and calibrated dBFS dimensions.
    static constexpr std::array<float,11> freqs{
        20,40,80,160,315,630,1250,2500,5000,10000,20000
    };
    for(const float f:freqs){
        const float x=freqToX(f);
        g.setFont(scalpel::finish::font(13.5f,false));
        g.setColour(juce::Colour(0xff707b86).withAlpha(.24f));
        g.drawVerticalLine(juce::roundToInt(x),r.getY(),r.getBottom());
        g.setColour(scalpel::finish::text);
        scalpel::omnis::text(g,hzText(f),{x-25,r.getBottom()+3,50,14},11,.82f);
    }
    // WP07: clean lens. Keep calibrated dBFS internally and on hover;
    // do not paint a permanent amplitude ruler or horizontal dBFS grid.
}
void BandsGraph::paintRails(juce::Graphics& g) const {
    using namespace scalpel::omnis;
    text(g,"PEAK (dBFS)",{1076,88,124,18},10,.78f);
    const auto peak=processor_.getPeakHoldDb();
    text(g,peak<=-140?juce::String("-inf"):juce::String(peak,2),{1076,109,124,34},24,.87f,true);
    for(int ch=0;ch<2;++ch){
        const float x=1214+ch*22.f;const float level=processor_.getChannelPeakDb(ch);
        for(int i=0;i<24;++i){g.setColour(juce::Colours::white.withAlpha(level>=-60+i*2.5f?.86f:.06f));g.fillRoundedRectangle(x,231-i*8.f,15,3.5f,.7f);}
        text(g,ch==0?"L":"R",{x,244,15,14},10,.75f);
    }
}
void BandsGraph::setScreenPowered(bool powered){
    if(screenPowered_==powered)return;
    screenPowered_=powered;shutdownCaptured_=false;
    // Snapshot on the next actual paint, not synchronously inside a host
    // parameter/timer callback. Closing during power-off must not start a
    // fresh software/GPU render just to capture an animation frame.
    if(powered)shutdownFrame_={};
    repaint();
}
void BandsGraph::paint(juce::Graphics& g){
    if(closingVisual_)return;
    const auto r=area();
    if(bootProgress_>=0.){
        paintStaticFrame(g);
        scalpel::omnis::crtIgnition(g,r,float(bootProgress_),opticalX_,opticalY_);
    }else if(displayVisible_>=1.&&screenPowered_){
        shutdownCaptured_=false;shutdownFrame_={};
        paintSignal(g);
    }else{
        paintStaticFrame(g);
        if(!screenPowered_){
            if(displayVisible_>0.){
                if(!shutdownCaptured_){
                    // Capture the last coherent analyzer frame once. The
                    // shutdown sequence never advances audio or re-renders the analyzer.
                    shutdownDpi_=juce::jlimit(.5f,2.f,g.getInternalContext().getPhysicalPixelScaleFactor());
                    shutdownFrame_=juce::Image(juce::Image::ARGB,std::max(1,juce::roundToInt(getWidth()*shutdownDpi_)),
                                              std::max(1,juce::roundToInt(getHeight()*shutdownDpi_)),true,juce::SoftwareImageType{});
                    juce::Graphics frame(shutdownFrame_);frame.addTransform(juce::AffineTransform::scale(shutdownDpi_));
                    paintSignal(frame);shutdownCaptured_=true;
                }
                scalpel::omnis::crtShutdown(g,r,shutdownFrame_,shutdownDpi_,float(1.-displayVisible_),opticalX_,opticalY_);
            }else{
                shutdownFrame_={};
                scalpel::omnis::crtGlass(g,r,opticalX_,opticalY_);
            }
        }else{
            scalpel::omnis::crtGlass(g,r,opticalX_,opticalY_);
            if(displayVisible_>0.){
                juce::Graphics::ScopedSaveState saved(g);g.reduceClipRegion(r.toNearestInt());
                // Brief reveal of live analyzer after the wordmark.
                const float h=r.getHeight()*float(displayVisible_);
                g.reduceClipRegion(r.withSizeKeepingCentre(r.getWidth(),h).toNearestInt());
                paintSignal(g);
            }
        }
    }
    paintRails(g);
}
juce::RectangleList<int> BandsGraph::soloSpectrumRegions(const scalpel::bands::Model& model,unsigned mask) const {
    juce::RectangleList<int> regions;
    const auto plot=area();
    if(mask==0){regions.add(plot.toNearestInt());return regions;}
    for(int band=0;band<scalpel::bands::count;++band){
        const auto& b=model.bands[(size_t)band];
        if(!b.present||!(mask&(1u<<band)))continue;
        const int left=juce::roundToInt(freqToX((float)b.left));
        const int right=juce::roundToInt(freqToX((float)b.right));
        regions.add(juce::Rectangle<int>(left,juce::roundToInt(plot.getY()),std::max(1,right-left),juce::roundToInt(plot.getHeight())).getIntersection(plot.toNearestInt()));
    }
    return regions;
}
void BandsGraph::paintSignal(juce::Graphics& g){
    ++paintedFrames_;
    const auto full=getLocalBounds().toFloat();
    const auto r=area();

    const bool polished=scalpel::finish::enabledForMode(mode_);
    const auto transform=getTransform();
    const float controlScale=std::sqrt(transform.mat00*transform.mat00+transform.mat10*transform.mat10);
    const float frameScale=juce::jlimit(.5f,6.f,controlScale*g.getInternalContext().getPhysicalPixelScaleFactor());
    const int frameWidth=juce::jmax(1,juce::roundToInt(getWidth()*frameScale));
    const int frameHeight=juce::jmax(1,juce::roundToInt(getHeight()*frameScale));
    if(staticFrame_.getWidth()!=frameWidth||staticFrame_.getHeight()!=frameHeight||staticFrameScale_!=frameScale){
        staticFrame_=juce::Image(juce::Image::ARGB,frameWidth,frameHeight,true,juce::SoftwareImageType{});
        juce::Graphics frame(staticFrame_);frame.addTransform(juce::AffineTransform::scale(frameScale));
        paintStaticFrame(frame);staticFrameScale_=frameScale;
    }
    g.setOpacity(1);g.drawImage(staticFrame_,full);
    // Glass belongs below calibrated telemetry, so its bezel cannot darken the
    // mute floor or contaminate the magnet and contour pigment readouts.
    scalpel::omnis::crtGlass(g,r,opticalX_,opticalY_,true);
    const auto bandModel=loadBandModel();
    const unsigned soloMask=processor_.getAuditionSoloMask();
    const auto audition=soloSpectrumRegions(bandModel,soloMask);
    for(int bandOrdinal=0;bandOrdinal<scalpel::bands::count;++bandOrdinal) {
        const auto& band=bandModel.bands[(size_t)bandOrdinal];
        if(!band.present||(soloMask!=0&&!(soloMask&(1u<<bandOrdinal)))||pval(processor_.apvts,
            processor_.editBandSwitchId(bandOrdinal,"on"))<0.5f)continue;
        const float x1=freqToX((float)band.left);
        const float x2=freqToX((float)band.right);
        const auto warning=peakWarnings_[(size_t)bandOrdinal];
        const auto accent=warning>0.f?juce::Colour(0xffd71916):
            (bandOrdinal==selected_/2?colour(bandOrdinal):juce::Colour(0xff85909b));
        g.setColour(accent.withAlpha(warning>0.f?warning*.33f:
            bandOrdinal==selected_/2?.095f:.017f));
        g.fillRect(x1,r.getY(),juce::jmax(0.0f,x2-x1),r.getHeight());
    }
    // Single live FFT envelope. X is 20-20k logarithmic Hz; Y is measured dBFS.
    // The area beneath the one curve is closed at the -rangeDb graph floor.
    // Display slope or spectral colouring never changes the audio path.
    // Projection and morph are applied to a local presentation copy only.
    // The measured FFT, peak data, hover readout and audio remain authoritative.
    const float rangeDb=juce::jlimit(24.f,144.f,pval(processor_.apvts,"analyze_display_range"));
    const float morph=juce::jlimit(0.f,1.f,pval(processor_.apvts,"analyze_trace_morph")*.01f);
    auto displayBands=bands_;
    if(morph>0.f){
        // Bounded five-bin triangular smoothing, zero is exact bypass.
        // Smooth in linear amplitude to avoid dragging narrow peaks toward
        // the silence floor; a flat spectrum and silence remain invariant.
        for(size_t i=0;i<bands_.size();++i){
            double sum=0.;
            for(int k=-2;k<=2;++k){
                const auto j=(size_t)juce::jlimit(0,(int)bands_.size()-1,(int)i+k);
                sum+=(3-std::abs(k))*std::pow(10.,bands_[j]/20.);
            }
            const float smoothed=(float)(20.*std::log10(std::max(1.e-12,sum/9.)));
            displayBands[i]=std::lerp(bands_[i],smoothed,morph);
        }
    }
    const auto project=[&](float db){return r.getY()+r.getHeight()*juce::jlimit(0.f,1.f,-db/rangeDb);};
    // Every visual layer uses the same continuous log-frequency address.
    const auto sampleContour=[](const auto& frame,float u){
        const float p=juce::jlimit(0.f,(float)frame.size()-1,u*(float)frame.size()-.5f);
        const int i=(int)p;
        return std::lerp(frame[(size_t)i],frame[(size_t)std::min(i+1,(int)frame.size()-1)],p-i);
    };
    constexpr float slope=0.f; // The dBFS ruler reports the measured spectrum without hidden tilt.
    const bool rawHeat=pval(processor_.apvts,"aura_color")>=0.5f;
    const auto companion=scalpel::optics::resolveCompanion(false,rawHeat,bloodActive_,opticalMode_);
    const bool heatOn=companion.heat,liquidOn=companion.liquid;
    const int material=companion.material;
    const bool cloudFamily=liquidOn;
    const bool reactiveOn=material==1;
    const bool thermalFamily=heatOn||reactiveOn;
    scalpel::optics::MaterialContext materialContext;
    materialContext.prepare(companion.selected,weatherInterpretation_.state());
    // CLOUD and REACTIVE share PRISMATICA geometry, not pigment.
    // HEAT MAP remains an absolute calibrated planar thermal presentation.
    const bool dimensionalFamily=cloudFamily; // REACTIVE uses CUSTOM-style planar material, not a second volumetric renderer.
    juce::Path spectrumPath,filledPath,peakPath;
    const int N=PRISMVSTAudioProcessor::labBars;
    for(int i=0;i<N;++i){
        const float frequency=prism::analysis::LabBands::centreFrequency(i);
        const float x=freqToX(frequency);
        const float db=surgery::displayDb(displayBands[(size_t)i],frequency,slope,rangeDb);
        const float y=project(db);
        const float peak=surgery::displayDb(peaks_[(size_t)i],frequency,slope,rangeDb);
        const float py=project(peak);
        if(i==0){
            spectrumPath.startNewSubPath(x,y);
            peakPath.startNewSubPath(x,py);
            filledPath.startNewSubPath(x,r.getBottom());
            filledPath.lineTo(x,y);
        }else{
            spectrumPath.lineTo(x,y);
            peakPath.lineTo(x,py);
            filledPath.lineTo(x,y);
        }
    }
    filledPath.lineTo(freqToX(20000.0f),r.getBottom());
    filledPath.closeSubPath();
    g.saveState();
    g.reduceClipRegion(r.toNearestInt());
    // SOLO is a graph audition projection of measured post-DSP audio.
    // Clip every material, rim and held peak to the exact union of selected
    // territories. Never overwrite raw FFT bins, change DSP, or set MUTE.
    if(soloMask!=0)g.reduceClipRegion(audition);
    // X-RAY TRACE is a post-material contour only. It is deliberately
    // absent from the material cache, renderer and weather inputs.
    const auto customRgb=static_cast<unsigned>(juce::roundToInt(pval(processor_.apvts,"analyze_custom_rgb")));
    const float orcaAmount=juce::jlimit(0.f,1.f,pval(processor_.apvts,"orca_resonance")*.01f);
    const std::array<float,8> opticalKey{rangeDb,morph,float(heatOn),float(liquidOn),float(material),float(mode_),float(customRgb),orcaAmount};
    const auto orcaAt=[&](float u){
        return scalpel::visual2::native::OrcaSonic::measure(
            sampleContour(temporalInput_,u),sampleContour(temporalInput_,std::max(0.f,u-2.f/N)),
            sampleContour(temporalInput_,std::min(1.f,u+2.f/N)),sampleContour(bands_,u));
    };
    // CLOUD's storage is independent of physical DPI and window resizing.
    // Other material rasters remain at their approved dimensions.
    const int materialWidth=dimensionalFamily?scalpel::cloudmembrane::width:720;
    const int materialHeight=dimensionalFamily?scalpel::cloudmembrane::height:144;
    if(mercuryMaterial_.getWidth()!=materialWidth||mercuryMaterial_.getHeight()!=materialHeight){
        mercuryMaterial_=juce::Image(juce::Image::ARGB,materialWidth,materialHeight,true,juce::SoftwareImageType{});
        mercuryPaintCount_=0;
    }
    const bool cloudChanged=cloudContourCache_!=displayBands||
        (orcaAmount>0.f&&cloudRawCache_!=temporalInput_);
    const bool needsNewFrame=mercuryPaintCount_==0||opticalKey!=opticalCacheKey_||
        (!frozen_&&(!dimensionalFamily||cloudChanged));
    // The selected material persists across the three control shelves.
    const bool optical=true;
    if(optical){
        if(needsNewFrame){
            opticalCacheKey_=opticalKey;mercuryPaintCount_=1;
            mercuryMaterial_.clear(mercuryMaterial_.getBounds());
            juce::Image::BitmapData pixels(mercuryMaterial_,juce::Image::BitmapData::readWrite);
            if(dimensionalFamily){
                using namespace scalpel::cloudmembrane;
                cloudContourCache_=displayBands;cloudRawCache_=temporalInput_;
                const auto& table=palette();
                for(int x=0;x<pixels.width;++x){
                    const float u=(x+.5f)/pixels.width;
                    const float top=unit(-sampleContour(displayBands,u)/rangeDb);
                    const int begin=firstRow(top);
                    if(begin>=pixels.height)continue;
                    const auto orca=orcaAmount>0.f?orcaAt(u):scalpel::visual2::native::OrcaSonic{};
                    // Positive crest/current only: CLOUD's ORCA must never
                    // introduce dark valley streaks. Full opacity inside the
                    // measured clip avoids band-tint leakage during drags.
                    const float resonance=orcaAmount*unit(orca.crest+.45f*orca.current);
                    std::array<std::uint32_t,depthSteps> local{};
                    const auto* colors=&table[x];
                    if(resonance>0.f){
                        for(int d=0;d<depthSteps;++d)local[d]=pack(shade(u,float(d)/(depthSteps-1),resonance));
                        colors=&local;
                    }
                    for(int y=begin;y<pixels.height;++y)
                        pixels.setPixelColour(x,y,juce::Colour((*colors)[depthIndex(top,y)]));
                }
            }else{
                for(int x=0;x<pixels.width;++x){
                    const float u=(x+.5f)/pixels.width;
                    const float level=scalpel::blood::unit((sampleContour(displayBands,u)+rangeDb)/rangeDb);
                    const float rawDb=sampleContour(temporalInput_,u);
                    const float left=sampleContour(temporalInput_,std::max(0.f,u-2.f/N));
                    const float right=sampleContour(temporalInput_,std::min(1.f,u+2.f/N));
                    const float top=1.f-level;
                    if(level<=0.f)continue;
                    const float alpha=scalpel::blood::smooth(level/.035f);
                    const auto orca=orcaAmount>0.f?orcaAt(u):scalpel::visual2::native::OrcaSonic{};
                    for(int y=0;y<pixels.height;++y){
                        const float v=(y+.5f)/pixels.height;
                        if(v<top)continue;
                        const float depth=(v-top)/level;
                        scalpel::optics::RGB lit{};
                        if(heatOn){
                            const float threshold=scalpel::optics::thermalThresholdDb(rawDb,-v*rangeDb);
                            lit=scalpel::optics::displayCalibratedThermal(threshold,depth);
                            const float gain=scalpel::visual2::native::orcaGain(rawDb,left,right,depth);
                            lit={lit.r*gain,lit.g*gain,lit.b*gain};
                        }else if(reactiveOn){
                            const auto base=scalpel::basic::surface(u,v);
                            const float luma=.2126f*base.r+.7152f*base.g+.0722f*base.b;
                            if(reactiveMaterial_.valid()){
                                const auto q=reactiveMaterial_.shade(u,depth,v,luma);
                                lit={q.r,q.g,q.b};
                            }else{
                                const auto q=sacredPrepared_.shade(u,depth,1.f,0.f);
                                const auto colour=scalpel::visual2::gamut(.70f*luma,scalpel::visual2::chroma({q.r,q.g,q.b}));
                                lit={colour.r,colour.g,colour.b};
                            }
                        }else if(material==3){
                            const auto base=scalpel::basic::surface(u,v);
                            const auto q=scalpel::visual2::native::customColour({base.r,base.g,base.b},customRgb);
                            lit={q.r,q.g,q.b};
                        }else{
                            const auto q=phantomMotion_.shade(u,depth,rawDb);
                            lit={q.r,q.g,q.b};
                        }
                        const auto c=orca.shade({lit.r,lit.g,lit.b},depth,orcaAmount,material,heatOn);
                        pixels.setPixelColour(x,y,juce::Colour::fromFloatRGBA(c.r,c.g,c.b,alpha));
                    }
                }
            }
        }
        juce::Graphics::ScopedSaveState measuredClip(g);
        g.reduceClipRegion(filledPath);
        // Band territory painting leaves a translucent solid brush (typically
        // alpha .017). JUCE image drawing inherits the current fill opacity.
        // The material already encodes its own per-pixel alpha: restore unity
        // before the bitmap draw, independently of selected band or page.
        g.setOpacity(1.f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(mercuryMaterial_,r);
    }else{
        juce::ColourGradient graphite(juce::Colour(0xff28292c).withAlpha(.64f),
            r.getX(),r.getY(),juce::Colour(0xff0a0b0c).withAlpha(.9f),
            r.getX(),r.getBottom(),false);
        g.setGradientFill(graphite);g.fillPath(filledPath);
    }
    const bool suppressOffStrokes=scalpel::trace::suppressOffStrokes(xrayActive_,companion.selected);
    // TRACE replaces the native pigment rim with one precise contour.
    // No second stroke, fill, internal wireframe, lighting or geometry change.
    if(xrayActive_){
        // CLOUD is composited later, above territory glass and response.
        if(!cloudFamily){
            g.setColour(juce::Colour(0xffd5dfe6));
            g.strokePath(spectrumPath,juce::PathStrokeType(1.25f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
    }else if(suppressOffStrokes||(material==3&&!heatOn&&!cloudFamily)){
        // PHANTOM/CLOUD/BASIC: no independent rim when TRACE is OFF.
    }else if(optical&&(heatOn||material==1||companion.selected==0)){
        for(int i=1;i<N;++i){
            const float u=(i+.5f)/N;
            const float threshold=scalpel::optics::thermalThresholdDb(temporalInput_[(size_t)i],displayBands[(size_t)i]);
            const auto col=reactiveOn&&reactiveMaterial_.valid()?([&]{
                const auto q=reactiveMaterial_.shade(u,0.f,0.f,.70f);return scalpel::optics::RGB{q.r,q.g,q.b};}()):
                reactiveOn?scalpel::optics::displayReactivePigment(threshold,materialContext.fusionAt(u)):
                heatOn?scalpel::optics::displayThermalPigment(threshold):
                companion.selected==0?scalpel::optics::rgb(0xc0a5e5):
                scalpel::optics::rim(u,prism::bands::visual::heatmapStrength(bands_[(size_t)i]),material,false,false,&materialContext);
            const auto lit=col;
            g.setColour(juce::Colour::fromFloatRGBA(lit.r,lit.g,lit.b,1.f));
            const float f0=prism::analysis::LabBands::centreFrequency(i-1),f1=prism::analysis::LabBands::centreFrequency(i);
            g.drawLine(freqToX(f0),project(surgery::displayDb(displayBands[(size_t)i-1],f0,slope,rangeDb)),
                freqToX(f1),project(surgery::displayDb(displayBands[(size_t)i],f1,slope,rangeDb)),1.25f);
        }
    }else{
        g.setColour(juce::Colour(0xffbfc3c6));
        g.strokePath(spectrumPath,juce::PathStrokeType(1.25f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    // Do not draw the gray historical peak contour of another monitor
    // while the FFT worker is settling. Keep the measured live spectrum.
    const bool matchingMonitor=!processor_.isPolyMatrixActive()||
        displayDomain_==processor_.getOutputMonitorDomain();
    if(!suppressOffStrokes&&matchingMonitor){
        g.setColour(juce::Colour(0xffd0d7e0).withAlpha(.24f));
        g.strokePath(peakPath,juce::PathStrokeType(.8f));
    }
    // Intentionally no outlined "heat bubbles": they obscured the true
    // contour and made HEAT MAP resemble a trail of rigid copper coins.
    g.restoreState();
    // All three shelves share the same EQ graph. The ANALYZE shelf's
    // spectral readout stays in the editor status strip, not a replacement graph.
    // No GPU readiness label in Floor 01: it was misleading and no GPU
    // device is initialized by the active X-RAY paint path.

    // The output FFT uses the right dBFS scale. The selected band's static
    // EQ target uses an independent signed dB scale and the actual filters.
    const int selectedBandTerritory=selected_/2;
    const double sr=processor_.getSampleRate()>=8000.0?processor_.getSampleRate():48000.0;
    const auto& selectedBand=bandModel.bands[(size_t)selectedBandTerritory];
    const bool selectedPresent=selectedBand.present;
    const float lowHz=(float)selectedBand.left,highHz=(float)selectedBand.right;
    const auto rid=[selectedBandTerritory](const char* id){
        return PRISMVSTAudioProcessor::bandTerritoryControlId(selectedBandTerritory,id);
    };
    const bool bandEnabled=selectedPresent&&pval(processor_.apvts,processor_.editBandSwitchId(selectedBandTerritory,"on"))>=.5f;
    const bool bandMuted=selectedPresent&&pval(processor_.apvts,PRISMVSTAudioProcessor::bandMuteId(selectedBandTerritory))>=.5f;
    const double gain=pval(processor_.apvts,processor_.editBandId(selectedBandTerritory,"gain_db"));
    const bool showResponse=selectedPresent&&!bandMuted;
    const auto responseY=[r](float db){return scalpel::dbaxis::responseY(db,r.getY(),r.getHeight());};
    const float baseY=responseY(0.f);
    const float overlayScale=juce::jlimit(.5f,4.f,g.getInternalContext().getPhysicalPixelScaleFactor());
    // One cached raster for all seven territories in the current edit domain.
    // Focus changes emphasis, never the visibility of another band's CARVEs.
    std::array<double,7*44> overlayKey{};
    for(int band=0;band<7;++band){
        const auto& bounds=bandModel.bands[(size_t)band];
        auto* k=overlayKey.data()+44*band;
        k[0]=sr;k[1]=getWidth();k[2]=getHeight();k[3]=selectedBandTerritory;
        k[4]=bounds.left;k[5]=bounds.right;k[6]=slot_;k[7]=mode_;
        k[8]=pval(processor_.apvts,processor_.editBandId(band,"gain_db"));
        k[9]=bounds.present&&pval(processor_.apvts,processor_.editBandSwitchId(band,"on"))>=.5f;
        k[10]=overlayScale;
        k[11]=bounds.present;
        k[28]=pval(processor_.apvts,PRISMVSTAudioProcessor::bandMuteId(band))>=.5f;
        for(int slot=0;slot<4;++slot){
            int i=12+slot*4;
            for(const auto* field:{"on","hz","q"})k[i++]=pval(processor_.apvts,processor_.editCarveId(band,slot,field));
            k[i]=processor_.getEditCarveGainDb(band,slot);
            k[30+slot]=pval(processor_.apvts,processor_.editCarveId(band,slot,"steepness"));
            k[35+slot]=pval(processor_.apvts,processor_.editCarveId(band,slot,"filter_type"));
        }
        k[29]=processor_.getCarveEditDomain();k[34]=colour(band).getARGB();
        k[39]=processor_.isPolyMatrixActive();k[40]=processor_.getCarveRouteRevision();
    }
    if(!responseOverlayValid_||responseOverlayKey_!=overlayKey){
        const int width=juce::jmax(1,juce::roundToInt(getWidth()*overlayScale));
        const int height=juce::jmax(1,juce::roundToInt(getHeight()*overlayScale));
        responseOverlay_=juce::Image(juce::Image::ARGB,width,height,true,juce::SoftwareImageType{});
        const std::array<double,3> probeKey{sr,(double)getWidth(),(double)getHeight()};
        if(responseProbeKey_!=probeKey){
            for(size_t i=0;i<responseProbes_.size();++i){
                const float f=20.f*std::pow(1000.f,(float)i/2048.f);
                responseProbes_[i]={freqToX(f),std::polar(1.0,
                    -2.0*std::numbers::pi*std::clamp((double)f,10.0,sr*.49)/sr)};
            }
            responseProbeKey_=probeKey;
        }
        juce::Graphics overlay(responseOverlay_);
        overlay.addTransform(juce::AffineTransform::scale(overlayScale));
        overlay.reduceClipRegion(r.toNearestInt());
        const auto magnitudeDb=[](std::complex<double> h){
            return (float)(20.0*std::log10(std::max(1e-12,std::abs(h))));
        };
        responseDb_.fill(0.f);
        // Selected band painted last so overlapping response strokes remain legible.
        for(int pass=0;pass<7;++pass){
            const int band=(selectedBandTerritory+pass+1)%7;
            const bool focused=band==selectedBandTerritory;
            const auto* k=overlayKey.data()+44*band;
            if(k[11]<.5)continue;
            const double lo=k[4],hi=k[5];
            const bool enabled=k[9]>=.5&&k[28]<.5;
            std::array<std::optional<excalibur::precision::Bell>,4> carves;
            std::array<double,4> weights{};
            std::array<int,4> types{};
            bool hasResponse=false;
            for(int slot=0;slot<4;++slot){
                const int i=12+slot*4;const double fc=k[i+1];
                const int type=juce::jlimit(0,9,juce::roundToInt(k[35+slot]));types[(size_t)slot]=type;
                if(k[i]<.5||fc<lo||fc>hi||fc>sr*.45)continue;
                excalibur::precision::Bell bell;
                if(!excalibur::precision::designType(sr,fc,k[i+2],k[i+3],
                    juce::jlimit(0,3,juce::roundToInt(k[30+slot])),type,bell))continue;
                carves[(size_t)slot]=bell;hasResponse=true;
                weights[(size_t)slot]=surgery::CarveEngine::boundaryWeight(fc,lo,hi);
            }
            if(!focused&&!hasResponse)continue;
            const scalpel::bands::TerritoryGainResponse bandLevel(sr,lo,hi,enabled?k[8]:0.);
            std::array<juce::Path,4> nodes,effective;
            // A move-only JUCE Path may still be empty. Explicit start flags
            // guarantee that the second and all later samples append lines.
            std::array<bool,4> targetStarted{},effectiveStarted{};
            const float xlo=freqToX((float)lo),xhi=freqToX((float)hi);
            for(size_t i=0;i<responseProbes_.size();++i){
                const auto& probe=responseProbes_[i];
                auto response=focused?bandLevel.transfer(probe.z1):std::complex<double>(1.);
                for(size_t slot=0;slot<carves.size();++slot){
                    if(!carves[slot])continue;
                    const auto contribution=types[slot]==0?
                        1.+weights[slot]*(excalibur::precision::transfer(*carves[slot],probe.z1)-1.):
                        excalibur::precision::localContribution(*carves[slot],sr,lo,hi,weights[slot],probe.z1);
                    // Static isolated contribution, including finite tap skirts.
                    // This is not a measurement of the nonlinear full mix.
                    if(focused&&enabled)response*=contribution;
                    const auto target=excalibur::precision::transfer(*carves[slot],probe.z1);
                    const bool bell=types[slot]==0;
                    const bool neutral=std::abs(k[12+slot*4+3])<.001&&excalibur::precision::usesGain(types[slot]);
                    // Classic bell: full signature response, directly driven by Q.
                    // Other shapes show their designed target inside the owning
                    // territory; the thinner continuous line is the local-mix estimate.
                    const bool visibleTarget=(bell&&!neutral)||(probe.x>=xlo&&probe.x<=xhi);
                    if(visibleTarget){
                        const auto y=responseY(magnitudeDb(target));
                        if(!targetStarted[slot]){nodes[slot].startNewSubPath(probe.x,y);targetStarted[slot]=true;}
                        else nodes[slot].lineTo(probe.x,y);
                    }
                    if(!bell&&enabled&&focused&&slot==(size_t)slot_){
                        const auto y=responseY(magnitudeDb(contribution));
                        if(!effectiveStarted[slot]){effective[slot].startNewSubPath(probe.x,y);effectiveStarted[slot]=true;}
                        else effective[slot].lineTo(probe.x,y);
                    }
                }
                if(focused)responseDb_[i]=magnitudeDb(response);
            }
            for(size_t slot=0;slot<nodes.size();++slot){
                if(nodes[slot].isEmpty())continue;
                const bool selected=focused&&slot==(size_t)slot_;
                if(!effective[slot].isEmpty()){
                    overlay.setColour(colour(band).brighter(.65f).withAlpha(.38f));
                    overlay.strokePath(effective[slot],juce::PathStrokeType(1.f));
                }
                const auto tint=colour(band).brighter(.65f);
                overlay.setColour(tint.withAlpha(enabled?(selected?.98f:.78f):.32f));
                const juce::PathStrokeType stroke(selected?2.f:1.5f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded);
                if(types[slot]==9){
                    // All-pass has a flat magnitude; dashed is the phase-only
                    // target, not a fabricated boost or cut.
                    juce::Path dashed;const float dash[]{5.f,3.f};
                    stroke.createDashedStroke(dashed,nodes[slot],dash,2);overlay.fillPath(dashed);
                }else overlay.strokePath(nodes[slot],stroke);
            }
        }
        responseOverlayKey_=overlayKey;responseOverlayValid_=true;
    }
    const bool compActive=bandEnabled&&pval(processor_.apvts,processor_.editBandId(selectedBandTerritory,"dynamics_mode"))>=2.f;
    const auto threshold=scalpel::dynamics::threshold(pval(processor_.apvts,processor_.editBandId(selectedBandTerritory,"comp_offset")));
    if(mode_==0&&compActive){
        juce::Graphics::ScopedSaveState clipped(g);
        g.reduceClipRegion(r.toNearestInt());
        const float left=freqToX(lowHz),right=freqToX(highHz);
        const float thresholdY=project((float)threshold);
        g.setColour(scalpel::finish::accent.withAlpha(.8f));
        const float dashes[]{3.f,3.f};
        g.drawDashedLine({left,thresholdY,right,thresholdY},dashes,2,1.f);
        // Gain bar is signed measured compressor action, separate from threshold.
        const float gainY=scalpel::dbaxis::responseY(appliedCompDb_,r.getY(),r.getHeight());
        const float zeroY=scalpel::dbaxis::responseY(0.f,r.getY(),r.getHeight());
        const auto ink=scalpel::finish::accent;
        g.setColour(ink.withAlpha(.22f));
        g.fillRect(left,std::min(zeroY,gainY),right-left,std::abs(gainY-zeroY));
        g.setColour(ink.withAlpha(.9f));
        g.drawHorizontalLine(juce::roundToInt(gainY),left,right);
        // No bouncing detector dot.
    }
    // No engineering telemetry or legacy SONAR prose over the primary lens.
    // Detailed numbers are available through the parameter shelf and hover.
    {
        juce::Graphics::ScopedSaveState selectedGlass(g);
        g.reduceClipRegion(r.toNearestInt());
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
            if(!bandModel.bands[(size_t)bandOrdinal].present||(soloMask!=0&&!(soloMask&(1u<<bandOrdinal))))continue;
            const float lo=freqToX((float)bandModel.bands[(size_t)bandOrdinal].left);
            const float hi=freqToX((float)bandModel.bands[(size_t)bandOrdinal].right);
            const float warning=peakWarnings_[(size_t)bandOrdinal];
            const bool focused=bandOrdinal==selectedBandTerritory;
            const auto tint=warning>0.f?juce::Colour(0xffed2d22):colour(bandOrdinal);
            juce::ColourGradient selection(
                tint.withAlpha(warning>0.f?.22f:(focused?.105f:.052f)),lo,r.getY(),
                tint.withAlpha(focused?.035f:.018f),hi,r.getY(),false);
            g.setGradientFill(selection);
            g.fillRect(lo,r.getY(),hi-lo,r.getHeight());
        }
        if(selectedPresent){
            const float warning=peakWarnings_[(size_t)selectedBandTerritory];
            const auto tint=warning>0.f?juce::Colour(0xffed2d22):colour(selectedBandTerritory);
            g.setColour(tint.withAlpha(warning>0.f?.95f:.60f));
            g.drawVerticalLine(juce::roundToInt(freqToX(selected_%2==0?lowHz:highHz)),
                               r.getY(),r.getBottom());
        }
    }
    // SOLO is an audition target, not a gain or mute curve. Preserve the
    // actual measured output FFT, and mark the complete union of present
    // selected territories, including when another band has visual focus.
    if(soloMask!=0){
        juce::Graphics::ScopedSaveState auditionLabels(g);
        g.reduceClipRegion(r.toNearestInt());
        for(int bandOrdinal=0;bandOrdinal<scalpel::bands::count;++bandOrdinal){
            const auto& band=bandModel.bands[(size_t)bandOrdinal];
            if(!band.present||!(soloMask&(1u<<bandOrdinal)))continue;
            const float lo=freqToX((float)band.left),hi=freqToX((float)band.right);
            // SOLO is text-only. Never paint a second coloured band or rail.
            const float w=juce::jmin(juce::jmax(34.f,hi-lo),r.getWidth());
            const float x=juce::jlimit(r.getX(),r.getRight()-w,(lo+hi-w)*.5f);
            g.setColour(colour(bandOrdinal).brighter(.35f));
            scalpel::omnis::text(g,"SOLO",{x,r.getY()+24.f,w,14.f},10,.93f,true);
        }
    }
    // MUTE is a territory command, not the selected band's gain response.
    // Draw its target independently for every present muted band, using
    // the current authoritative boundary snapshot on every paint. The live
    // FFT and peak paths above remain measured, never synthetically zeroed.
    {
        juce::Graphics::ScopedSaveState muteTargets(g);
        g.reduceClipRegion(r.toNearestInt());
        for(int bandOrdinal=0;bandOrdinal<scalpel::bands::count;++bandOrdinal){
            const auto& band=bandModel.bands[(size_t)bandOrdinal];
            if(!band.present||pval(processor_.apvts,PRISMVSTAudioProcessor::bandMuteId(bandOrdinal))<.5f)continue;
            const float lo=freqToX((float)band.left),hi=freqToX((float)band.right);
            const float floor=r.getBottom()-2.f;
            const auto pigment=colour(bandOrdinal).brighter(.65f);
            juce::Path target;
            target.startNewSubPath(lo,baseY);target.lineTo(lo,floor);
            target.lineTo(hi,floor);target.lineTo(hi,baseY);
            g.setColour(pigment);
            g.strokePath(target,juce::PathStrokeType(2.f));
            if(hi-lo>=36.f)
                scalpel::omnis::text(g,"MUTE",{lo,floor-19.f,hi-lo,15.f},10,.95f,true);
        }
    }
    // CLOUD TRACE is a final vector overlay, independent of the raster and
    // band tint. Keep a single measured contour with a dark keyline and
    // silver-white core for contrast on either side of the membrane edge.
    if(xrayActive_&&cloudFamily){
        juce::Graphics::ScopedSaveState traceClip(g);
        g.reduceClipRegion(r.toNearestInt());
        if(soloMask!=0)g.reduceClipRegion(audition);
        g.setOpacity(1.f);
        g.setColour(juce::Colour(0xff30243f));
        g.strokePath(spectrumPath,juce::PathStrokeType(3.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0xfff5f7ff));
        g.strokePath(spectrumPath,juce::PathStrokeType(1.35f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    // CARVE response remains above optical traces and selection glass, below
    // native handles. Every shelf uses the same cached response layer.
    g.setOpacity(1.f);g.drawImage(responseOverlay_,full);
    // Both boundary handles always live on one horizontal rail.
    g.setColour(scalpel::finish::text.withAlpha(.65f));
    g.drawHorizontalLine(juce::roundToInt(r.getCentreY()),r.getX(),r.getRight());
    // Two-pass z-order keeps the selected BAND boundary pair above neighbors.
    for(int pass=0;pass<2;++pass)
    for(int i=0;i<prism::bands::v2::kNodes;++i){
        const int bandOrdinal=i/2;
        if(!bandModel.bands[(size_t)bandOrdinal].present)continue;
        const auto anchor=i%2?scalpel::bands::Anchor::right:
                                scalpel::bands::Anchor::left;
        const auto linked=bandModel.touchingNeighbor(bandOrdinal,anchor);
        const int linkedNode=linked.band<0?-1:
            linked.band*2+(linked.anchor==scalpel::bands::Anchor::right);
        if(linkedNode>=0&&i>linkedNode)continue; // one fused shared magnet
        const bool focused=bandOrdinal==selectedBandTerritory||linked.band==selectedBandTerritory;
        if(focused!=(pass==1))continue;
        const float hz=(float)bandModel.frequency(bandOrdinal,anchor);
        const float guideX=freqToX(hz);
        const auto magnet=boundaryPoint(i,bandModel);
        const float x=magnet.x,y=magnet.y;
        const bool enabled=pval(processor_.apvts,
            processor_.editBandSwitchId(bandOrdinal,"on"))>=0.5f;
        const bool solo=pval(processor_.apvts,
             processor_.editBandSwitchId(bandOrdinal,"solo"))>=0.5f;
        // Vertical guides represent frequency boundaries, not gain movements.
        const auto col=bandOrdinal==selectedBandTerritory&&peakWarnings_[(size_t)bandOrdinal]>0.f?
            juce::Colour(0xffff4f38):
            colour(bandOrdinal);
        g.setColour(col.withAlpha(enabled?(focused?0.85f:0.65f):0.045f));
        g.drawVerticalLine(juce::roundToInt(guideX),r.getY(),r.getBottom());
        g.setColour(col.withAlpha(enabled?(focused?0.24f:0.045f):0.025f));
        g.fillEllipse(x-10,y-10,20,20);
        if(std::abs(x-guideX)>10.5f){g.setColour(col.withAlpha(.55f));g.drawLine(guideX,y,x,y,1.f);}
        const auto disabled=juce::Colour(polished?0xff49545b:0xff6d6056);
        if(linked.band>=0){
            const bool partnerEnabled=pval(processor_.apvts,processor_.editBandSwitchId(linked.band,"on"))>=.5f;
            const auto own=enabled?col:disabled;
            const auto partner=partnerEnabled?colour(linked.band):disabled;
            const auto leftColour=anchor==scalpel::bands::Anchor::right?own:partner;
            const auto rightColour=anchor==scalpel::bands::Anchor::right?partner:own;
            const auto bounds=juce::Rectangle<float>(x-6.5f,y-6.5f,13.f,13.f);
            {
                juce::Graphics::ScopedSaveState half(g);
                g.reduceClipRegion(juce::Rectangle<float>(x-7.f,y-7.f,7.f,14.f).toNearestInt());
                g.setColour(leftColour);g.fillEllipse(bounds);
            }
            {
                juce::Graphics::ScopedSaveState half(g);
                g.reduceClipRegion(juce::Rectangle<float>(x,y-7.f,7.f,14.f).toNearestInt());
                g.setColour(rightColour);g.fillEllipse(bounds);
            }
        }else{
            g.setColour(enabled?col:disabled);g.fillEllipse(x-6.5f,y-6.5f,13,13);
        }
        if(enabled||i==selected_||solo||focused){
            g.setColour(linked.band>=0?juce::Colours::white:
                (solo?juce::Colours::white:col.brighter(0.65f)));
            g.drawEllipse(x-9,y-9,18,18,i==selected_?2.0f:1.2f);
        }
        // Precise BAND selection details live in the contextual control shelf,
        // not in floating text that masks live spectrum or CARVE contours.
    }
    // All active, in-territory nodes remain visible across BAND/CARVE/ANALYZE.
    // An inactive parent is displayed dimly, not as an active EQ response.
    for(int pass=0;pass<7;++pass){
        const int band=(selectedBandTerritory+pass+1)%7;
        const auto& territory=bandModel.bands[(size_t)band];
        if(!territory.present)continue;
        const bool focused=band==selectedBandTerritory;
        const auto tint=colour(band).brighter(.25f);
        const bool audible=pval(processor_.apvts,processor_.editBandSwitchId(band,"on"))>=.5f
            &&pval(processor_.apvts,PRISMVSTAudioProcessor::bandMuteId(band))<.5f;
        for(int slot=0;slot<surgery::ui::kSlotsPerBand;++slot){
            const auto id=[this,band,slot](const char* field){return processor_.editCarveId(band,slot,field);};
            if(pval(processor_.apvts,id("on"))<.5f)continue;
            const float hz=pval(processor_.apvts,id("hz"));
            if(hz<territory.left||hz>territory.right||hz>sr*.45)continue;
            const int type=juce::roundToInt(pval(processor_.apvts,id("filter_type")));
            const float x=freqToX(hz),y=responseY((float)excalibur::precision::markerDb(type,processor_.getEditCarveGainDb(band,slot)));
            const bool selected=focused&&slot==slot_;
            g.setColour(tint.withAlpha(audible?.42f:.18f));
            g.drawVerticalLine(juce::roundToInt(x),y,r.getBottom());
            g.setColour(juce::Colour(0xff0c1820));
            g.fillEllipse(x-10.5f,y-10.5f,21.f,21.f);
            g.setColour(tint.brighter(.35f).withAlpha(audible?1.f:.48f));
            g.drawEllipse(x-10.5f,y-10.5f,21.f,21.f,selected?2.8f:1.8f);
            g.setColour(selected?juce::Colours::white:tint.withAlpha(audible?1.f:.48f));
            g.fillEllipse(x-6.f,y-6.f,12.f,12.f);
        }
    }
    // Real polycarbonate reflection sits above signal light and nodes, while
    // native labels/readouts remain crisp above the optical layer.

    const auto domain=displayDomain_;
    const auto peak=peakReadouts_[(size_t)selectedBandTerritory];
    const bool fullMaster=processor_.isPolyMatrixActive()&&processor_.getCarveEditDomain()==3&&domain==0;
    const juce::String output=(domain==1?juce::String("MID"):domain==2?juce::String("SIDE"):fullMaster?juce::String("MASTER"):juce::String("STEREO"))+
        (displayInput_?" IN":" OUT");
    const juce::String info=output+"  /  BAND "+juce::String(selectedBandTerritory+1)+
        " PEAK "+(peak<=-140.f?juce::String("--"):juce::String(peak,1)+" dBFS");
    g.setColour(juce::Colours::white.withAlpha(.82f));
    g.setFont(juce::Font(juce::FontOptions("Segoe UI",11.0f,juce::Font::bold)));
    scalpel::omnis::text(g,info,r.reduced(12.f).removeFromTop(15.f),11,.82f,true,0,-1);
    if(bandMuted){
        scalpel::omnis::text(g,"MUTE TARGET",r.reduced(10.f).removeFromTop(15.f),11,.90f,false,0,1);
    }
    if(showResponse&&!bandMuted){
        const auto graphLabel=bandEnabled
            ? "BAND LEVEL  "+juce::String(gain>=0.0?"+":"")+juce::String(gain,1)+" dB"
            : juce::String("BAND OFF");
        g.setColour(scalpel::finish::ice.withAlpha(.9f));
        scalpel::omnis::text(g,graphLabel,r.reduced(10.f).removeFromTop(15.f),11,.90f,false,0,1);
        if(mode_==0&&compActive){
            static constexpr std::array<const char*,8> ratioText{
                "AUTO","2:1","3:1","4:1","6:1","8:1","12:1","20:1"};
            const int ratioIndex=juce::jlimit(0,7,juce::roundToInt(pval(processor_.apvts,processor_.editBandId(selectedBandTerritory,"comp_ratio"))));
            const auto dynamics="COMP "+juce::String(ratioText[(size_t)ratioIndex])+"  /  THR "+
                juce::String(threshold,1)+" dBFS  /  NET "+juce::String(appliedCompDb_>0?"+":"")+juce::String(appliedCompDb_,1)+" dB";
            g.setColour(scalpel::finish::accent.withAlpha(.82f));
            g.setFont(juce::Font(juce::FontOptions("Segoe UI",9.0f,juce::Font::bold)));
            auto status=r.reduced(10.f).removeFromTop(30.f);status.removeFromTop(15.f);
            scalpel::omnis::text(g,dynamics,status,9,.82f,false,0,1);
        }
    }
    // Only the refracted glow has inertia. The measured spectrum, markers
    // and target curves remain registered to the calibrated frequency axis.
    if(std::abs(opticalX_)+std::abs(opticalY_)>.08f){
        juce::Graphics::ScopedSaveState glass(g);g.reduceClipRegion(r.toNearestInt());
        g.setColour(juce::Colour(0xffff3558).withAlpha(.075f));
        g.strokePath(spectrumPath,juce::PathStrokeType(4.f),
                     juce::AffineTransform::translation(opticalX_*.54f,opticalY_*.54f));
    }
    // Hover is a pointer readout, not another magnetic boundary.
    // During a magnet drag report committed geometry, not pointer overshoot.
    const bool magnetTip=dragging_>=0||draggingInterior_>=0;
    if((magnetTip||(hover_&&r.contains(mouse_)))&&draggingCarve_<0){
        const float freq=dragging_>=0?(float)bandModel.frequency(dragging_/2,
            dragging_%2?scalpel::bands::Anchor::right:scalpel::bands::Anchor::left)
            :xToFreq(std::clamp(mouse_.x,r.getX(),r.getRight()));
        const int bar=prism::analysis::LabBands::indexForFrequency(freq);
        if(!magnetTip&&hitNode(mouse_)<0){
            g.setColour(juce::Colours::white.withAlpha(0.26f));
            g.drawVerticalLine(juce::roundToInt(mouse_.x),r.getY(),r.getBottom());
        }
        // Retain the frequency readout over idle magnets without a duplicate guide.
        juce::String text=hzText(freq)+" Hz ~"+pitchText(freq)+" / "+
                (soloMask!=0&&!audition.containsPoint(juce::Point<int>{juce::roundToInt(mouse_.x),juce::roundToInt(mouse_.y)})
                    ?juce::String("SOLO EXCLUDED"):juce::String(bands_[(size_t)bar],1)+" dBFS");
        if(showResponse){
            const auto p=(size_t)std::clamp((int)std::lround(std::log(freq/20.f)*2048.0/std::log(1000.0)),0,2048);
            const auto db=responseDb_[p];
            text+=" / EQ TARGET "+(db>=0?juce::String("+"):juce::String())+juce::String(db,1)+" dB";
        }
        const int hoveredCarve=hitCarveNode(mouse_);
        if(hoveredCarve>=0) {
            const int bandOrdinal=hoveredCarve/4,slot=hoveredCarve%4;
            const auto id=[this,bandOrdinal,slot](const char* suffix){
                return processor_.editCarveId(bandOrdinal,slot,suffix);
            };
            const int type=juce::jlimit(0,9,juce::roundToInt(pval(processor_.apvts,id("filter_type"))));
            text="BAND "+juce::String(bandOrdinal+1)+" / C"+juce::String(slot+1)+" / "+excalibur::precision::typeNames[(size_t)type]+" / "+
                 hzText(pval(processor_.apvts,id("hz")))+" Hz / Q "+
                 juce::String(pval(processor_.apvts,id("q")),2)+" / GAIN "+
                 juce::String(processor_.getEditCarveGainDb(bandOrdinal,slot),1)+" dB";
        }
        if(dragging_>=0)text=hzText(freq)+" Hz";
        else if(draggingInterior_>=0){
            const auto& moved=bandModel.bands[(size_t)draggingInterior_];
            text=hzText((float)moved.left)+" Hz - "+hzText((float)moved.right)+" Hz";
        }
        // Reserve left and right for the band peak and level/COMP readouts.
        // Fit unusually long CARVE measurements entirely inside the centre slot.
        const auto dock=r.reduced(236.f,10.f).removeFromTop(15.f);
        if(dock.getWidth()>0.f){
            juce::Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(dock.toNearestInt());
            g.setFont(scalpel::omnis::font(11.f));
            g.setColour(juce::Colours::white.withAlpha(.94f));
            g.drawFittedText(text,dock.toNearestInt(),juce::Justification::centred,1,.74f);
        }
    }
}
int BandsGraph::hitCarveTab(juce::Point<float> point) const {
    // C1–C4 buttons were moved off the graph into the physical CARVE shelf.
    juce::ignoreUnused(point);
    return -1;
}
int BandsGraph::hitCarveNode(juce::Point<float> point) const {
    const auto model=loadBandModel();
    const double sr=processor_.getSampleRate()>=8000.?processor_.getSampleRate():48000.;
    float nearest=15.f;int target=-1;
    for(int band=0;band<7;++band){
        const auto& bounds=model.bands[(size_t)band];if(!bounds.present)continue;
        for(int slot=0;slot<4;++slot){
            const auto id=[this,band,slot](const char* field){return processor_.editCarveId(band,slot,field);};
            if(pval(processor_.apvts,id("on"))<.5f)continue;
            const float hz=pval(processor_.apvts,id("hz"));
            if(hz<bounds.left||hz>bounds.right||hz>sr*.45)continue;
            const auto plot=area();
            const int type=juce::roundToInt(pval(processor_.apvts,id("filter_type")));
            const float y=scalpel::dbaxis::responseY((float)excalibur::precision::markerDb(type,processor_.getEditCarveGainDb(band,slot)),plot.getY(),plot.getHeight());
            const float distance=point.getDistanceFrom({freqToX(hz),y});
            const int candidate=band*4+slot;
            const bool selected=band==selected_/2&&slot==slot_;
            // Nearest real node wins. Current focus only breaks an exact
            // pixel tie; a stale C4 focus cannot steal a C1 hit.
            if(distance<15.f&&(target<0||distance<nearest-.05f||
                (selected&&std::abs(distance-nearest)<=.05f))){
                nearest=distance;target=candidate;
            }
        }
    }
    return target;
}
void BandsGraph::mouseDown(const juce::MouseEvent& e){
    if(closingVisual_)return;
    mouse_=e.position;hover_=true;
    // Magnet context takes priority on the actual magnet across all shelves.
    // Empty ANALYZE graph keeps the display-range menu.
    if(e.mods.isPopupMenu()){
        const int magnet=hitNode(e.position);
        if(magnet>=0){selectNode(magnet);popup(nullptr,e.getScreenPosition(),magnet);return;}
    }
    if(e.mods.isPopupMenu()&&mode_==3){
        juce::PopupMenu menu,range;
        auto menuLook=std::make_shared<SurgeryLookAndFeel>();menuLook->setOmnisEnabled(true);
        menu.setLookAndFeel(menuLook.get());range.setLookAndFeel(menuLook.get());
        
        const int current=juce::roundToInt(pval(processor_.apvts,"analyze_display_range"));
        // Keep every legacy 1 dB setting accessible in grouped submenus.
        for(int start=24;start<=144;start+=12){
            juce::PopupMenu group;group.setLookAndFeel(menuLook.get());
            const int end=std::min(start+11,144);
            for(int v=start;v<=end;++v)group.addItem(1000+v,juce::String(v)+" dB",true,current==v);
            range.addSubMenu(juce::String(start)+"–"+juce::String(end)+" dB",group);
        }
        menu.addItem(2060,"60 dB — Factory",true,current==60);
        menu.addItem(2120,"120 dB — Deep",true,current==120);
        menu.addItem(2144,"144 dB — Forensic",true,current==144);
        menu.addSubMenu("DISPLAY RANGE: "+juce::String(current)+" dB",range);
        const double graphHz=area().contains(e.position)?xToFreq(e.position.x):0.;
        appendMissingBandMenu(menu,graphHz);
        juce::Component::SafePointer<BandsGraph> safe(this);
        const auto screen=e.getScreenPosition();
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withDeletionCheck(*this)
            .withTargetScreenArea({screen.x,screen.y,1,1}),[safe,graphHz,menuLook](int id){
                if(safe==nullptr||safe->closingVisual_)return;
                if(id>=addMissingBandMenuBase&&id<addMissingBandMenuBase+7){
                    safe->restoreBandFromMenu(id-addMissingBandMenuBase,graphHz);return;
                }
                if(id==2060||id==2120||id==2144)id-=1000;
                if(id<1024||id>1144)return;
                change(safe->processor_,"analyze_display_range",float(id-1000));safe->repaint();
            });
        return;
    }
    if(!e.mods.isPopupMenu()&&mode_==1){
        const int tab=hitCarveTab(e.position);
        if(tab>=0){
            if(onSelectCarve)onSelectCarve(tab);
            repaint();
            return;
        }
        const int hit=hitCarveNode(e.position);
        if(hit>=0){
            const int bandOrdinal=hit/4,slot=hit%4;
            selectNode(bandOrdinal*2);
            // Dragging only moves an explicitly enabled, visible CARVE.
            endCarveGesture();
            draggingCarve_=slot;dragCarveBand_=bandOrdinal;
            dragCarveDomain_=processor_.getCarveEditDomain();
            dragCarveRevision_=processor_.getCarveRouteRevision();
            dragStartX_=e.position.x;
            dragStartHz_=pval(processor_.apvts,
                processor_.editCarveId(bandOrdinal,slot,"hz"));
            fineDragging_=e.mods.isCtrlDown();
            if(onSelectCarve)onSelectCarve(slot);
            for(int field=0;field<2;++field){
                const auto* suffix=field==0?"hz":"gain_db";
                auto*& p=dragCarveParameters_[(size_t)field];
                p=processor_.apvts.getParameter(processor_.domainCarveId(bandOrdinal,slot,dragCarveDomain_,suffix));
                if(p)p->beginChangeGesture();
            }
            return;
        }
    }
    // Normal clicks preserve the active band's handle priority. A deliberate
    // triple-click is the sole gesture that cycles to a neighboring band dot.
    const bool cycleCoincidentBand=!e.mods.isPopupMenu()&&e.getNumberOfClicks()>=3;
    const int hit=hitNode(e.position,cycleCoincidentBand);
    if(hit>=0)selectNode(hit);
    if(e.mods.isPopupMenu()){
        const int interior=hit>=0?hit/2:hitBandInterior(e.position);
        if(interior>=0){selectNode(interior*2);popup(nullptr,e.getScreenPosition());}
        else if(area().contains(e.position)){
            // Empty rail is a first-class context target, not a dead zone.
            juce::PopupMenu menu;
            auto menuLook=std::make_shared<SurgeryLookAndFeel>();menuLook->setOmnisEnabled(true);menu.setLookAndFeel(menuLook.get());
            const double graphHz=xToFreq(e.position.x);
            appendMissingBandMenu(menu,graphHz);
            if(menu.getNumItems()>0){
                const auto screen=e.getScreenPosition();
                juce::Component::SafePointer<BandsGraph> safe(this);
                menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withDeletionCheck(*this)
                    .withTargetScreenArea({screen.x,screen.y,1,1}),[safe,graphHz,menuLook](int id){
                        if(safe!=nullptr&&!safe->closingVisual_&&id>=addMissingBandMenuBase&&id<addMissingBandMenuBase+7)
                            safe->restoreBandFromMenu(id-addMissingBandMenuBase,graphHz);
                    });
            }
        }
        return;
    }
    dragging_=hit;
    draggingInterior_=-1;
    snapTargetHz_=0.0;
    if(dragging_>=0){
        dragStartX_=e.position.x;
        dragStartHz_=param(dragging_,"hz");
        dragStartModel_=dragOriginalModel_=loadBandModel();
        releasedMagnetDrag_=dragStartModel_.isReleased(dragging_/2,dragging_%2?scalpel::bands::Anchor::right:scalpel::bands::Anchor::left);
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        repaint();
    }else{
        draggingInterior_=hitBandInterior(e.position);
        if(draggingInterior_>=0){
            selectNode(draggingInterior_*2);
            dragStartX_=e.position.x;
            dragStartModel_=dragOriginalModel_=loadBandModel();
            bodyDragGlobal_=e.mods.isCtrlDown();
            repaint();
        }
    }
}
void BandsGraph::mouseDrag(const juce::MouseEvent& e){
    if(closingVisual_)return;
    // MouseMove is not delivered during a captured drag. Never retain the
    // mouse-down position as the hover position in subsequent frames.
    mouse_=e.position;hover_=area().contains(mouse_);
    if(draggingCarve_>=0){
        if(processor_.getCarveEditDomain()!=dragCarveDomain_||
           processor_.getCarveRouteRevision()!=dragCarveRevision_||
           selected_/2!=dragCarveBand_){endCarveGesture();return;}
        const int bandOrdinal=dragCarveBand_,slot=draggingCarve_;
        const auto id=[this,bandOrdinal,slot](const char* s){
            return processor_.domainCarveId(bandOrdinal,slot,dragCarveDomain_,s);
        };
        const float a=param(bandOrdinal*2,"hz"),b=param(bandOrdinal*2+1,"hz");
        const bool fine=e.mods.isCtrlDown();
        if(fine&&!fineDragging_){
            // Ctrl may be pressed in the middle of a drag: anchor current value.
            dragStartX_=e.position.x;
            dragStartHz_=pval(processor_.apvts,id("hz"));
        }
        fineDragging_=fine;
        const float next=surgery::precision::scrubFrequency(
            dragStartHz_,e.position.x-dragStartX_,xToFreq(e.position.x),
            fine,a,b);
        change(processor_,id("hz"),next);
        const int type=juce::roundToInt(pval(processor_.apvts,id("filter_type")));
        if(!fine&&excalibur::precision::usesGain(type)){
            const auto plot=area();
            const auto gain=scalpel::dbaxis::responseDb(e.position.y,plot.getY(),plot.getHeight());
            change(processor_,id("gain_db"),std::clamp((type==1||type==3)?2.f*gain:gain,-40.f,40.f));
            change(processor_,id("depth"),0.0f);
        }
        repaint();return;
    }
    if(draggingInterior_>=0){
        const bool global=e.mods.isCtrlDown();
        if(global!=bodyDragGlobal_){
            dragStartModel_=loadBandModel();dragStartX_=e.position.x;
            bodyDragGlobal_=global;
        }
        auto model=dragStartModel_;
        const double start=xToFreq(dragStartX_);
        const double now=xToFreq(e.position.x);
        scalpel::excalibur::translate(model,draggingInterior_,std::log2(now/start),global,
            scalpel::bands::Anchor::left,scalpel::bands::Anchor::right);
        storeBandModel(model);
        repaint();return;
    }
    if(dragging_<0)return;
    auto model=loadBandModel();
    const int bandOrdinal=dragging_/2;
    const auto anchor=dragging_%2?scalpel::bands::Anchor::right:
                                  scalpel::bands::Anchor::left;
    const double pointerHz=xToFreq(freqToX(dragStartHz_)+e.position.x-dragStartX_);
    const double next=snappedFrequency(pointerHz,e.mods.isCtrlDown()||releasedMagnetDrag_,bandOrdinal,anchor);
    // Resolve the first contact even when pointer events skip across a seam.
    // Ctrl retains the protected unsnapped, non-latching fine gesture.
    if(releasedMagnetDrag_){
        // Entire gesture is detached: no snap-back or automatic re-latching
        // when a tiny initial separation is followed by another mouse event.
        model.moveAnchorClamped(bandOrdinal,anchor,next,false);
    }else{
        const bool complete=e.mods.isCtrlDown()?model.moveSeam(bandOrdinal,anchor,next):model.moveMagnet(bandOrdinal,anchor,next);
        if(!complete){
            if(!e.mods.isCtrlDown())model.relinkTouching(bandOrdinal);
            model.moveAnchorClamped(bandOrdinal,anchor,next,true);
        }
    }
    if(model.frequency(bandOrdinal,anchor)!=next){
        // Discard pointer overshoot at a stop/contact: reversal responds at once.
        dragStartHz_=(float)model.frequency(bandOrdinal,anchor);dragStartX_=e.position.x;
    }
    if(model.link(bandOrdinal,anchor).band>=0)snapTargetHz_=0.0;
    storeBandModel(model);
    repaint();
}
void BandsGraph::mouseUp(const juce::MouseEvent& e){
    if(closingVisual_)return;
    endCarveGesture();
    endBandGesture();
    // Geometry changes park CARVEs in DSP; never overwrite stored frequencies.
    dragging_=-1;draggingInterior_=-1;snapTargetHz_=0.0;releasedMagnetDrag_=false;
    // Refresh hover/cursor even if the pointer stays stationary after release.
    mouseMove(e);
}
void BandsGraph::mouseMove(const juce::MouseEvent& e){
    if(closingVisual_)return;
    mouse_=e.position;
    const bool inside=area().contains(e.position);
    hover_=inside;
    const bool overMagnet=inside&&hitNode(e.position)>=0;
    setMouseCursor(juce::MouseCursor(overMagnet?juce::MouseCursor::DraggingHandCursor:
        inside?juce::MouseCursor::CrosshairCursor:juce::MouseCursor::NormalCursor));
    repaint();
}
void BandsGraph::mouseEnter(const juce::MouseEvent& e){mouseMove(e);}
void BandsGraph::mouseExit(const juce::MouseEvent&){if(closingVisual_)return;hover_=false;setMouseCursor(juce::MouseCursor::NormalCursor);repaint();}
void BandsGraph::mouseDoubleClick(const juce::MouseEvent& e){
    if(closingVisual_)return;
    if(e.mods.isPopupMenu()||!area().contains(e.position))return;
    const int carve=hitCarveNode(e.position);
    const int boundary=hitNode(e.position,false);
    const int interior=hitBandInterior(e.position);
    if(draggingCarve_>=0||dragging_>=0||draggingInterior_>=0)mouseUp(e);
    if(carve>=0){selectNode((carve/4)*2);if(onSelectCarve)onSelectCarve(carve%4);return;}
    auto model=loadBandModel();
    const int band=boundary>=0?boundary/2:interior;
    if(band>=0&&model.bands[(size_t)band].present){
        selectNode(band*2);const auto& b=model.bands[(size_t)band];
        const double hz=std::clamp((double)xToFreq(e.position.x),b.left,b.right);
        const int slot=processor_.addNeutralCarve(band,processor_.getCarveEditDomain(),hz);
        if(slot>=0&&onSelectCarve)onSelectCarve(slot);
        repaint();return;
    }
    // Empty graph remains explicit placement for an absent band.
    int slot=!model.bands[(size_t)(selected_/2)].present?selected_/2:-1;
    if(slot<0)for(int i=0;i<7;++i)if(!model.bands[(size_t)i].present){slot=i;break;}
    if(slot>=0&&model.addAt(slot,xToFreq(e.position.x),model.bands[(size_t)slot].domain)>=0){
        storeBandModel(model);selectNode(slot*2);repaint();
    }
}
void BandsGraph::mouseWheelMove(const juce::MouseEvent& e,
                                const juce::MouseWheelDetails& wheel){
    if(closingVisual_)return;
    const int hit=mode_==1?hitCarveNode(e.position):-1;
    if(hit<0)return; // wheel over BAND boundary never changes another parameter
    const int bandOrdinal=hit/4,slot=hit%4;
    selectNode(bandOrdinal*2);
    const auto id=[this,bandOrdinal,slot](const char* suffix){
        return processor_.editCarveId(bandOrdinal,slot,suffix);
    };
    if(onSelectCarve)onSelectCarve(slot);
    if(e.mods.isCtrlDown()){
        const float a=param(bandOrdinal*2,"hz"),b=param(bandOrdinal*2+1,"hz");
        const auto frequency=surgery::precision::scrubWheelFrequency(
            pval(processor_.apvts,id("hz")),wheel.deltaY*10.0f,a,b);
        change(processor_,id("hz"),frequency);
    }else{
        // Wheel changes mathematical quality factor; Shift grants finer steps.
        const float q=surgery::precision::adjustQ(
            pval(processor_.apvts,id("q")),wheel.deltaY*10.0f,
            e.mods.isShiftDown());
        change(processor_,id("q"),q);
    }
    repaint();
}
void BandsGraph::popup(juce::Component* bandButton,juce::Point<int> screenPoint,int magnetNode){
    const int bandOrdinal=selected_/2;
    auto model=loadBandModel();
    juce::PopupMenu menu;
    // A popup may outlive the editor. Its callback retains its finish.
    auto menuLook=std::make_shared<SurgeryLookAndFeel>();menuLook->setOmnisEnabled(true);menu.setLookAndFeel(menuLook.get());
    
    if(model.bands[(size_t)bandOrdinal].present){
        juce::PopupMenu routing;routing.setLookAndFeel(menuLook.get());
        
        const char* domains[]{"STEREO","MID","SIDE"};
        // Match the graph's MID / STEREO / SIDE controls; retain parameter IDs.
        for(const int domain:{1,0,2}){
            auto candidate=model;
            const bool available=candidate.setDomain(bandOrdinal,static_cast<scalpel::bands::Domain>(domain));
            const auto label=juce::String(domains[domain])+(available?"":" (BAND OVERLAP)");
            routing.addItem(10+domain,label,available,(int)model.bands[(size_t)bandOrdinal].domain==domain);
        }
        menu.addSubMenu("BAND EQ DOMAIN: "+juce::String(domains[(int)model.bands[(size_t)bandOrdinal].domain]),routing);
        if(magnetNode>=0){
            const auto anchor=magnetNode%2?scalpel::bands::Anchor::right:scalpel::bands::Anchor::left;
            if(model.touchingNeighbor(bandOrdinal,anchor).band>=0){
                menu.addSeparator();menu.addItem(40,"UNLINK MAGNET");
                for(int slot=0;slot<scalpel::bands::count;++slot){
                    auto trial=model;
                    if(trial.insertAtSeam(slot,bandOrdinal,anchor))menu.addItem(50+slot,"INSERT BAND "+juce::String(slot+1));
                }
            }
        }
        const int editDomain=processor_.getCarveEditDomain();
        menu.addSeparator();
        menu.addItem(70,"ADD CARVE",processor_.freeCarveSlot(bandOrdinal,editDomain)>=0);
        juce::PopupMenu steepness;steepness.setLookAndFeel(menuLook.get());
        const char* shapes[]{"CLASSIC","PRECISE","STEEP","SURGICAL"};
        for(int slot=0;slot<4;++slot){
            juce::PopupMenu profiles;profiles.setLookAndFeel(menuLook.get());
            const int selectedProfile=juce::roundToInt(pval(processor_.apvts,processor_.domainCarveId(bandOrdinal,slot,editDomain,"steepness")));
            for(int shape=0;shape<4;++shape)profiles.addItem(80+slot*4+shape,shapes[shape],true,shape==selectedProfile);
            steepness.addSubMenu("C"+juce::String(slot+1),profiles);
        }
        menu.addSubMenu("CARVE STEEPNESS",steepness);
        menu.addItem(71,"REMOVE CARVE C"+juce::String(slot_+1));
        menu.addSeparator();
        menu.addItem(3,"REMOVE BAND");
        appendMissingBandMenu(menu,0.);
        menu.addItem(30,"MUTE",true,pval(processor_.apvts,PRISMVSTAudioProcessor::bandMuteId(bandOrdinal))>=.5f);
    }else{
        if(bandButton==nullptr)return;
        menu.addItem(6,"ADD BAND",canRestoreBandFromMenu(bandOrdinal));
    }
    const juce::Component::SafePointer<BandsGraph> safe(this);
    auto options=juce::PopupMenu::Options().withTargetComponent(
        bandButton!=nullptr?bandButton:this)
        .withMaximumNumColumns(1).withStandardItemHeight(28);
    if(bandButton==nullptr){
        const auto bounds=getScreenBounds();
        options=options.withTargetScreenArea({screenPoint.x,screenPoint.y,1,1})
            .withPreferredPopupDirection(screenPoint.y>bounds.getCentreY()
                ?juce::PopupMenu::Options::PopupDirection::upwards
                :juce::PopupMenu::Options::PopupDirection::downwards);
    }
    const auto menuPeer=magnetNode>=0?model.touchingNeighbor(bandOrdinal,magnetNode%2?scalpel::bands::Anchor::right:scalpel::bands::Anchor::left):scalpel::bands::Link{};
    const int menuDomain=processor_.getCarveEditDomain(),menuSlot=slot_;
    const auto menuRevision=processor_.getCarveRouteRevision();
    const double menuHz=bandButton?std::sqrt(model.bands[(size_t)bandOrdinal].left*model.bands[(size_t)bandOrdinal].right):
        xToFreq((float)getLocalPoint(nullptr,screenPoint).x);
    menu.showMenuAsync(options.withDeletionCheck(*this),[safe,bandOrdinal,magnetNode,menuPeer,menuDomain,menuSlot,menuHz,menuRevision,menuLook](int id){
            if(safe==nullptr||safe->closingVisual_||id<=0)return;
            auto& graph=*safe;
            if(id==6){graph.restoreBandFromMenu(bandOrdinal);return;}
            if(id>=addMissingBandMenuBase&&id<addMissingBandMenuBase+7){
                graph.restoreBandFromMenu(id-addMissingBandMenuBase);return;
            }
            if(id>=80&&id<96){
                if(graph.processor_.getCarveEditDomain()!=menuDomain||graph.processor_.getCarveRouteRevision()!=menuRevision)return;
                const auto layout=graph.loadBandModel();if(!layout.bands[(size_t)bandOrdinal].present)return;
                const int slot=(id-80)/4,profile=(id-80)%4;
                graph.processor_.setCarveOccupied(bandOrdinal,slot,menuDomain);
                change(graph.processor_,graph.processor_.domainCarveId(bandOrdinal,slot,menuDomain,"steepness"),(float)profile);
                graph.repaint();return;
            }
            if(id==70||id==71){
                if(graph.processor_.getCarveEditDomain()!=menuDomain||graph.processor_.getCarveRouteRevision()!=menuRevision)return;
                if(id==71){graph.processor_.removeCarve(bandOrdinal,menuSlot,menuDomain);graph.repaint();return;}
                const auto model=graph.loadBandModel();const auto& b=model.bands[(size_t)bandOrdinal];
                if(!b.present)return;
                const int slot=graph.processor_.addNeutralCarve(bandOrdinal,menuDomain,std::clamp(menuHz,b.left,b.right));
                if(slot>=0){graph.selectNode(bandOrdinal*2);if(graph.onSelectCarve)graph.onSelectCarve(slot);}
                graph.repaint();return;
            }
            if(id==30){graph.toggleBandMuteFromMenu(bandOrdinal);return;}
            if(id>=10 && id<=12){graph.setBandDomainFromMenu(bandOrdinal,id-10);return;}
            auto layout=graph.loadBandModel();
            if(id==40||(id>=50&&id<57)){
                if(magnetNode<0)return;
                const auto anchor=magnetNode%2?scalpel::bands::Anchor::right:scalpel::bands::Anchor::left;
                const auto peer=layout.touchingNeighbor(bandOrdinal,anchor);
                if(peer.band<0||peer.band!=menuPeer.band||peer.anchor!=menuPeer.anchor)return;
                if(id==40){if(!layout.releaseMagnet(bandOrdinal,anchor))return;}
                else if(!layout.insertAtSeam(id-50,bandOrdinal,anchor))return;
            }else if(id==3)layout.remove(bandOrdinal);
            else return;
            graph.storeBandModel(layout);
            if(id>=50&&id<57)graph.selectNode((id-50)*2);
            graph.repaint();
        });
}

BandsEditor::BandsEditor(PRISMVSTAudioProcessor& p)
: scalpel::lifecycle::Tail("editor all members and bases destroyed",this),
  juce::AudioProcessorEditor(&p),processor_(p),graph_(p) {
    // The editor owns an opaque, edge-to-edge chassis surface. The host's
    // non-client window chrome remains outside the plugin's control.
    setOpaque(true);
    lookAndFeel_.setOmnisEnabled(true);
    setLookAndFeel(&lookAndFeel_);
    // POWER is the inverse of the existing host-visible bypass parameter.
    // Keep the established icon, placement and CRT feedback.
    graphPower_.setClickingTogglesState(true);
    const bool initiallyPowered=pval(processor_.apvts,"surgery_bypass")<0.5f;
    graphPower_.setToggleState(initiallyPowered,juce::dontSendNotification);
    const auto powerNow=juce::Time::getMillisecondCounterHiRes();
    powerScreen_.reset(initiallyPowered,powerNow);
    graph_.setDisplayVisibility(powerScreen_.update(powerNow,initiallyPowered).graphVisibility);
    graphPower_.onClick=[this]{
        if(auto* parameter=processor_.apvts.getParameter("surgery_bypass")){
            const auto value=parameter->convertTo0to1(graphPower_.getToggleState()?0.f:1.f);
            if(parameter->getValue()!=value){
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost(value);
                parameter->endChangeGesture();
            }
        }
        const bool powered=pval(processor_.apvts,"surgery_bypass")<0.5f;
        graphPower_.setToggleState(powered,juce::dontSendNotification);
        const auto now=juce::Time::getMillisecondCounterHiRes();
        updatePowerScreen(now);
    };
    addAndMakeVisible(graphPower_);addChildComponent(transitionShield_);transitionShield_.setComponentID("aura-transition-shield");

    addAndMakeVisible(graph_);
    graph_.onSelectNode=[this](int n){bindNode(n);};
    graph_.onSelectCarve=[this](int slot){
        selectCarveSlot(slot);
        if(mode_!=1)setMode(1); // Foreground slot selection opens its real controls.
    };
    for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
        auto& b=bandTerritoryButtons_[(size_t)bandOrdinal];
        b.setButtonText("BAND "+juce::String(bandOrdinal+1));
        b.onClick=[this,bandOrdinal](){graph_.selectNode(bandOrdinal*2);};
        b.onContext=[this,bandOrdinal](){graph_.showBandTerritoryMenu(bandOrdinal,bandTerritoryButtons_[(size_t)bandOrdinal]);};
        b.setColour(juce::TextButton::textColourOffId,
                    juce::Colour::fromRGB(192,213,220));
        addAndMakeVisible(b);
    }
    for(auto* label:{&title_,&selection_,&status_,&gainLabel_,
                     &thresholdLabel_,&carveFrequencyLabel_,&carveDepthLabel_,
                     &carveQLabel_,&analyzerDepthLabel_,
                     &analyzerSlopeLabel_,&analyzerMemoryLabel_,&analyzerLegend_}){
        addAndMakeVisible(*label);
        label->setColour(juce::Label::textColourId,juce::Colour::fromRGB(205,224,229));
        label->setFont(juce::Font(juce::FontOptions("Segoe UI",12.0f,juce::Font::plain)));
        label->setJustificationType(juce::Justification::centredLeft);
    }
    title_.setText("SCALPEL +",juce::dontSendNotification);
    analyzerLegend_.setFont(juce::Font(juce::FontOptions("Segoe UI",12.0f,juce::Font::bold)));
    analyzerLegend_.setText("SPECTRAL COLOR   /   LEVEL",
                            juce::dontSendNotification);
    title_.setFont(juce::Font(juce::FontOptions("Segoe UI",24.0f,juce::Font::bold)));
    selection_.setFont(juce::Font(juce::FontOptions("Segoe UI",12.0f,juce::Font::bold)));
    status_.setFont(juce::Font(juce::FontOptions("Segoe UI",11.5f,juce::Font::plain)));
    status_.setJustificationType(juce::Justification::centredRight);
    for(auto* s:{&gain_,&threshold_,&limitAmount_}){
        addAndMakeVisible(*s);rotary(*s,"",0.0);
        s->setColour(juce::Slider::rotarySliderFillColourId,juce::Colour::fromRGB(143,192,204));
        s->setColour(juce::Slider::rotarySliderOutlineColourId,juce::Colour::fromRGB(38,55,65));
        s->setColour(juce::Slider::textBoxTextColourId,juce::Colour::fromRGB(239,243,245));
        s->setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);
        s->setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
    }
    // BAND MODE's two signed controls share an exact 270-degree scale:
    // minimum at bottom-left, zero at twelve o'clock, maximum at bottom-right.
    gain_.setComponentID("band-gain-dial");
    threshold_.setComponentID("band-threshold-dial");
    threshold_.setMouseDragSensitivity(900);
    gain_.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,
                              juce::MathConstants<float>::pi*2.75f,true);
    threshold_.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,
                                   juce::MathConstants<float>::pi*2.75f,true);
    gainLabel_.setText("BAND GAIN",juce::dontSendNotification);

    thresholdLabel_.setText("COMP CONTROL",juce::dontSendNotification);
    limitAmount_.setTextValueSuffix(" %");
    limitAmount_.setDoubleClickReturnValue(true,0.0);
    for(auto* b:{&mono_,&on_,&solo_,&phase_,&limit_}){
        b->setClickingTogglesState(true);
        b->setColour(juce::TextButton::buttonColourId,juce::Colour::fromRGB(24,38,47));
        b->setColour(juce::TextButton::buttonOnColourId,juce::Colour::fromRGB(43,153,166));
        b->setColour(juce::TextButton::textColourOffId,juce::Colours::white);
        b->setColour(juce::TextButton::textColourOnId,juce::Colours::white);
        addAndMakeVisible(*b);
    }
    // The two labels are commands, not independent toggle latches. Drive the
    // shared APVTS state explicitly so BAND MODE cannot desynchronise ON/OFF.
    on_.setClickingTogglesState(false);
    on_.setTriggeredOnMouseDown(true);
    on_.onClick=[this]{setSelectedEnabled(false,true);};
    addAndMakeVisible(off_);
    off_.setClickingTogglesState(false);
    off_.setTriggeredOnMouseDown(true);
    off_.onClick=[this]{setSelectedEnabled(false,false);};
    static constexpr const char* labels[]{"BAND MODE","CARVE","ANALYZE"};
    for(int i=0;i<3;++i){
        auto& b=modeButtons_[(size_t)i];
        b.setButtonText(labels[i]);
        b.onClick=[this,i]{setMode(scalpel::reference::modePages[(size_t)i]);};
        addAndMakeVisible(b);
    }
    masterLabel_.setComponentID("master-caption");
    masterLabel_.setTitle("Master override: full processed stereo mix");
    masterLabel_.onClick=[this]{selectMonitorView(MonitorView::master);};
    addAndMakeVisible(masterLabel_);
    // Reflect recalled host routing without writing it during editor creation.
    const int recalledDomain=processor_.getMasterDomain();
    monitorView_=recalledDomain==1?MonitorView::mid:recalledDomain==2?MonitorView::side:
        processor_.getCarveEditDomain()==0?MonitorView::stereo:MonitorView::master;
    if(!processor_.isPolyMatrixActive())
        processor_.setCarveEditDomain(recalledDomain==0?(monitorView_==MonitorView::stereo?0:3):recalledDomain);
    graph_.refreshCarveDomain();
    const char* domains[]{"STEREO","MID","SIDE"};
    for(int i=0;i<3;++i){
        auto& button=masterButtons_[(size_t)i];
        button.setButtonText(domains[i]);
        button.setComponentID("master-output-"+juce::String(i));
        button.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff222327));
        button.setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff393b3f));
        button.setColour(juce::TextButton::textColourOffId,juce::Colour(0xffcdd3da));
        button.setColour(juce::TextButton::textColourOnId,juce::Colour(0xffecf0f3));
        button.onClick=[this,i]{selectMonitorView(static_cast<MonitorView>(i+1));};
        addAndMakeVisible(button);
    }
    for(int i=0;i<4;++i){
        auto& b=carveSlotButtons_[(size_t)i];
        b.setButtonText("C"+juce::String(i+1));
        b.onClick=[this,i]{selectCarveSlot(i);};
        b.onContext=[this,i]{showCarveTypeMenu(i);};
        addAndMakeVisible(b);
    }
    for(auto* s:{&carveFrequency_,&carveDepth_,&carveQ_}){
        rotary(*s,"",0.0);addAndMakeVisible(*s);
    }
    carveDepth_.setComponentID("carve-gain-dial");
    carveDepth_.setDoubleClickReturnValue(true,0.0);
    gain_.setNumDecimalPlacesToDisplay(2);gain_.setTextValueSuffix(" dB");
    carveFrequency_.setNumDecimalPlacesToDisplay(2);carveFrequency_.setTextValueSuffix(" Hz");
    carveDepth_.setNumDecimalPlacesToDisplay(2);carveDepth_.setTextValueSuffix(" dB");
    carveQ_.setDoubleClickReturnValue(true,surgery::precision::defaultCarveQ);

    carveQ_.onValueChange=[this]{updateCarveTightness();};
    // The slider/host still hold raw Q; only editable UI text is tightness.
    carveQ_.textFromValueFunction=[](double q){return juce::String(surgery::calibration::qPosition(q)*100.0,1);};
    carveQ_.valueFromTextFunction=[](const juce::String& text){return surgery::calibration::qFromPosition(text.getDoubleValue()/100.0);};
    carveQ_.setNumDecimalPlacesToDisplay(1);
    carveFrequencyLabel_.setText("FREQUENCY",juce::dontSendNotification);
    carveDepthLabel_.setText("CARVE GAIN",juce::dontSendNotification);
    carveQLabel_.setText("Q WIDTH",juce::dontSendNotification);
    for(auto* b:std::array<juce::TextButton*,2>{&carveOn_,&carveDynamic_}){
        b->setClickingTogglesState(true);
        addAndMakeVisible(*b);
    }
    carveOn_.setClickingTogglesState(false);
    carveOn_.setTriggeredOnMouseDown(true);
    carveOn_.onClick=[this]{setSelectedEnabled(true,true);};
    addAndMakeVisible(carveOff_);
    carveOff_.setClickingTogglesState(false);
    carveOff_.setTriggeredOnMouseDown(true);
    carveOff_.onClick=[this]{setSelectedEnabled(true,false);};
    analyzerDepthLabel_.setText("HEAT MAP",juce::dontSendNotification);
    analyzerSlopeLabel_.setText("FREEZE",juce::dontSendNotification);
    analyzerMemoryLabel_.setText("VISUAL DECAY",juce::dontSendNotification);
    analyzerDepth_.addItem("MIX -60 dBFS",1);
    analyzerDepth_.addItem("DEEP -120 dBFS",2);
    analyzerDepth_.addItem("FORENSIC -144 dBFS",3);
    addAndMakeVisible(analyzerDepth_);
    analyzerDepthA_=std::make_unique<ComboA>(processor_.apvts,"analyzer_depth",analyzerDepth_);
    for(auto* s:{&analyzerSlope_,&analyzerMemory_}){
        rotary(*s,"",s==&analyzerSlope_?0.0:1.5);
        addAndMakeVisible(*s);
    }
    analyzerSlopeA_=std::make_unique<SliderA>(processor_.apvts,"analyzer_slope",analyzerSlope_);
    analyzerMemoryA_=std::make_unique<SliderA>(processor_.apvts,"aura_memory",analyzerMemory_);
    analyzerMemory_.setNumDecimalPlacesToDisplay(2);
    // Preserve the established two-decimal OLED readout.
    analyzerMemory_.textFromValueFunction=[](double raw){
        const auto v=scalpel::visual2::native::decayReadout(raw);
        return juce::String(std::abs(v)<.005?0.:v,2);
    };
    analyzerMemory_.valueFromTextFunction=[](const juce::String& text){
        return scalpel::visual2::native::decayRaw(text.getDoubleValue());
    };
    analyzerMemory_.updateText();
    analyzerMemory_.setDoubleClickReturnValue(true,.18);
    traceMorphLabel_.setText("TRACE MORPH",juce::dontSendNotification);
    displayRangeLabel_.setText("RESONANCE",juce::dontSendNotification);
    for(auto* label:{&traceMorphLabel_,&displayRangeLabel_}){
        addAndMakeVisible(*label);
        label->setColour(juce::Label::textColourId,scalpel::finish::text);
        label->setJustificationType(juce::Justification::centred);
    }
    rotary(traceMorph_," %",0.0);rotary(displayRange_," %",0.0);
    traceMorph_.setComponentID("analyze-trace-morph");
    displayRange_.setComponentID("analyze-resonance");
    analyzerMemory_.setComponentID("analyze-visual-decay");
    addAndMakeVisible(traceMorph_);addAndMakeVisible(displayRange_);
    traceMorphA_=std::make_unique<SliderA>(processor_.apvts,"analyze_trace_morph",traceMorph_);
    displayRangeA_=std::make_unique<SliderA>(processor_.apvts,"orca_resonance",displayRange_);
    displayRange_.setDoubleClickReturnValue(true,0.0);
    traceMorph_.setNumDecimalPlacesToDisplay(0);
    displayRange_.setNumDecimalPlacesToDisplay(0);
    heatToggle_.setClickingTogglesState(true);
    addAndMakeVisible(heatToggle_);
    heatToggle_.onClick=[this]{chooseOpticalCompanion(4,heatToggle_.getToggleState());};
    xrayButton_.setClickingTogglesState(true);
    // Optical modes inherit the protected lower 2x2 control block.
    const std::array<const char*,4> opticalLabels{"PHANTOM","REACTIVE","HEATMAP","CUSTOM"};
    for(int i=0;i<4;++i){
        if(i==2)continue; // legacy optical HEATMAP remains host-automatable.
        auto& b=opticalButtons_[(size_t)i];
        b.setButtonText(opticalLabels[(size_t)i]);
        b.setClickingTogglesState(false);
        b.onClick=[this,i]{chooseOpticalCompanion(i);if(i==3)showCustomWheel();};
        addAndMakeVisible(b);
    }
    vitalButton_.setComponentID("black-blood-vital");
    vitalButton_.setClickingTogglesState(true);
    addAndMakeVisible(vitalButton_);
    vitalButton_.onClick=[this]{chooseOpticalCompanion(2,vitalButton_.getToggleState());};
    addAndMakeVisible(xrayButton_);
    xrayAttachment_=std::make_unique<ButtonA>(processor_.apvts,"scalpel_xray",xrayButton_);
    freezeButton_.setClickingTogglesState(true);
    freezeButton_.onClick=[this]{
        graph_.setFrozen(freezeButton_.getToggleState());
        freezeButton_.setButtonText(graph_.isFrozen()?"RESUME":"FREEZE");
    };
    addAndMakeVisible(freezeButton_);
    weatherMode_.addItem("Standard+",8);addAndMakeVisible(weatherMode_);
    weatherModeA_=std::make_unique<SurgeryVisualChoiceAttachment>(*processor_.apvts.getParameter("sonar_visual_style"),*processor_.apvts.getParameter("sonar_weather_mode"),weatherMode_);
    jukeMode_.addItemList({"Real Jukebox","Storm Tube","Symbiote Flow","Pulse Rail","Ambient Idle","Off"},1);addAndMakeVisible(jukeMode_);
    jukeModeA_=std::make_unique<ComboA>(processor_.apvts,"juke_mode",jukeMode_);
    jukeModeLabel_.setText("JUKE MODE",juce::dontSendNotification);addAndMakeVisible(jukeModeLabel_);
    jukeModeLabel_.setFont(juce::Font(juce::FontOptions("Segoe UI",11.f,juce::Font::plain)));jukeModeLabel_.setColour(juce::Label::textColourId,juce::Colour(0xffb8c5d1));
    reducedMotion_.setClickingTogglesState(true);addAndMakeVisible(reducedMotion_);
    reducedMotionA_=std::make_unique<ButtonA>(processor_.apvts,"sonar_reduced_motion",reducedMotion_);
    analyzerLegend_.setText("SONAR 2.1 / VISUAL MODE",juce::dontSendNotification);
    compressor_.addItemList({ "OFF", "176E", "CE1B" },1);
    ratio_.addItemList({"AUTO","2:1","3:1","4:1","6:1","8:1","12:1","20:1"},1);
    detector_.addItemList({ "LINKED", "DUAL M/S", "MID ONLY", "SIDE ONLY" },1);
    for(auto* box:std::array<juce::ComboBox*,3>{&compressor_,&ratio_,&detector_})addAndMakeVisible(*box);
    compLabel_.setText("COMPRESSION",juce::dontSendNotification);
    ratioLabel_.setText("RATIO",juce::dontSendNotification);
    detectorLabel_.setText("DYNAMIC",juce::dontSendNotification);
    for(auto* label:{&compLabel_,&ratioLabel_,&detectorLabel_,&outputLabel_}){
        label->setFont(juce::Font(juce::FontOptions("Segoe UI",11.0f,juce::Font::plain)));
        label->setColour(juce::Label::textColourId,juce::Colour(0xffafc8cf));
        addAndMakeVisible(*label);
    }
    for(auto* button:std::array<juce::TextButton*,6>{&bypass_,&compare_,&copy_,&save_,&load_,&peakHold_})addAndMakeVisible(*button);
    peakHold_.onClick=[this]{processor_.resetPeakHold();graph_.clearPeakReadouts();peakHold_.confirmRecall();};
    bypass_.setClickingTogglesState(true);
    bypassA_=std::make_unique<ButtonA>(processor_.apvts,"surgery_bypass",bypass_);
    compare_.onClick=[this]{processor_.switchComparison();refreshEditor(true);};
    copy_.onClick=[this]{processor_.copyComparison();};
    save_.onClick=[this]{choosePreset(true);};
    load_.onClick=[this]{choosePreset(false);};
    output_.setSliderStyle(juce::Slider::LinearHorizontal);
    output_.setTextBoxStyle(juce::Slider::TextBoxBelow,false,118,20);
    output_.setComponentID("master-output-trim");
    output_.setNumDecimalPlacesToDisplay(1);
    output_.setColour(juce::Slider::trackColourId,juce::Colour(0xff9ba7b0));
    output_.setColour(juce::Slider::thumbColourId,juce::Colour(0xffe2e6eb));
    output_.setTextValueSuffix(" dB");output_.setDoubleClickReturnValue(true,0.0);
    outputLabel_.setText("OUTPUT",juce::dontSendNotification);
    addAndMakeVisible(output_);
    outputA_=std::make_unique<SliderA>(processor_.apvts,"surgery_output_db",output_);
    // A clean Sanyo/Game Boy control face: no inherited Surgery status strip,
    // output gain fader, bypass, A/B, copy or file buttons on the chassis.
    // The associated APVTS parameters/preset code survive for DAW compatibility.
    for(auto* button:{&bypass_,&compare_,&copy_,&save_,&load_})
        button->setVisible(false);
    peakHold_.setVisible(true);
    peakHold_.setButtonText("RESET");
    output_.setVisible(true);outputLabel_.setVisible(true);
    outputLabel_.setJustificationType(juce::Justification::centred);
    outputLabel_.setText("MASTER OUTPUT",juce::dontSendNotification);
    bindNode(0);setMode(0);
    // Host resize handles remain available without JUCE's generic corner grip.
    // Every user resize is snap-locked to the approved 224:131 rack face and
    // clamped to tested minimum/maximum sizes.
    setResizable(true,false);
    setResizeLimits(scalpel::omnis::minWidth,scalpel::omnis::minHeight,scalpel::omnis::maxWidth,scalpel::omnis::maxHeight);
    if(auto* constrainer=getConstrainer())constrainer->setFixedAspectRatio(scalpel::omnis::editorAspect);
    setSize(scalpel::omnis::defaultWidth,scalpel::omnis::defaultHeight);
    addMouseListener(this,true);
    screenReady_=true;
    timerCallback();startTimerHz(60);
}
BandsEditor::~BandsEditor(){
    // The owner must become inert before anything can dispatch callbacks.
    scalpel::lifecycle::trace("editor destructor begin",this);
    closing_=true;screenReady_=false;
    stopTimer();
    scalpel::lifecycle::trace("editor timer stopped",this);
    removeMouseListener(this);
    // Close without animating or touching the host bypass parameter.
    transition_.running=false;outgoing_={};incoming_={};
    graph_.prepareForClose();
    rackBackground_={};
    scalpel::lifecycle::trace("editor graph closed",this);
    // Detach all parameter listeners before focus/LAF teardown. No host
    // parameter writes or attachment callbacks may originate from closing UI.
    disconnectControls();
    scalpel::lifecycle::trace("editor controls disconnected",this);
    // End editable child sessions before LAF changes recreate slider labels.
    // Discard pending text on destruction rather than writing to the host.
    for(auto* child:getChildren())
        if(auto* slider=dynamic_cast<juce::Slider*>(child))
            slider->hideTextBox(true);
    scalpel::lifecycle::trace("editor numbers dismissed",this);
    closeCustomWheel();
    customCallout_.reset();
    presetChooser_.reset();
    // Restore Canon's member-owned child lifetime. Do not forcibly remove
    // every child during native wrapper teardown (which dispatches hierarchy
    // and focus callbacks). Controls are already inert and entries closed.
    scalpel::lifecycle::trace("editor clear look and feel begin",this);
    setLookAndFeel(nullptr);
    scalpel::lifecycle::trace("editor destructor body complete",this);
}
void BandsEditor::disconnectControls(){
    compressor_.onChange=nullptr;
    weatherModeA_.reset();jukeModeA_.reset();reducedMotionA_.reset();
    xrayAttachment_.reset();carveFrequencyA_.reset();carveQA_.reset();carveDepthA_.reset();
    carveOnA_.reset();carveDynamicA_.reset();
    gainA_.reset();limitAmountA_.reset();analyzerSlopeA_.reset();analyzerMemoryA_.reset();
    traceMorphA_.reset();displayRangeA_.reset();thresholdA_.reset();analyzerDepthA_.reset();
    monoA_.reset();onA_.reset();soloA_.reset();phaseA_.reset();limitA_.reset();
    compressorA_.reset();ratioA_.reset();detectorA_.reset();outputA_.reset();bypassA_.reset();
}
void BandsEditor::choosePreset(bool saving){
    presetChooser_=std::make_unique<juce::FileChooser>(saving?"Save SCALPEL + preset":"Load SCALPEL + preset",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("SCALPEL +.surgerypreset"),"*.surgerypreset");
    const auto chooserFlags=saving?(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting):
        (juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles);
    presetChooser_->launchAsync(chooserFlags,[safe=juce::Component::SafePointer<BandsEditor>(this),saving](const juce::FileChooser& chooser){
        if(safe==nullptr||safe->closing_)return;
        auto file=chooser.getResult();if(file==juce::File{})return;
        const bool ok=saving?safe->processor_.savePreset(file.withFileExtension("surgerypreset")):safe->processor_.loadPreset(file);
        if(!ok)juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Preset could not be opened",
            saving?"Could not write this preset. Choose a writable folder.":"Choose a valid SCALPEL + preset file.");
        safe->refreshEditor(true);
    });
}
void BandsEditor::showCarveTypeMenu(int slot){
    if(slot<0||slot>=4)return;
    selectCarveSlot(slot);
    const int band=node_/2,domain=processor_.getCarveEditDomain();
    const auto revision=processor_.getCarveRouteRevision();
    if(!processor_.magneticBandModel().bands[(size_t)band].present)return;
    const auto parameter=processor_.domainCarveId(band,slot,domain,"filter_type");
    const int current=juce::roundToInt(pval(processor_.apvts,parameter));
    juce::PopupMenu menu;
    auto menuLook=std::make_shared<SurgeryLookAndFeel>();menuLook->setOmnisEnabled(true);menu.setLookAndFeel(menuLook.get());
    for(int type=0;type<10;++type)
        menu.addItem(100+type,excalibur::precision::typeNames[(size_t)type],true,type==current);
    menu.addSeparator();
    juce::PopupMenu profiles;profiles.setLookAndFeel(menuLook.get());
    const int steepness=juce::roundToInt(pval(processor_.apvts,processor_.domainCarveId(band,slot,domain,"steepness")));
    const char* names[]{"CLASSIC","PRECISE","STEEP","SURGICAL"};
    for(int i=0;i<4;++i)profiles.addItem(120+i,names[i],true,i==steepness);
    menu.addSubMenu("STEEPNESS",profiles);
    menu.addSeparator();menu.addItem(130,"REMOVE CARVE",processor_.isCarveOccupied(band,slot,domain));
    juce::Component::SafePointer<BandsEditor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&carveSlotButtons_[(size_t)slot]).withDeletionCheck(*this)
        .withMaximumNumColumns(1).withStandardItemHeight(28),[safe,band,slot,domain,revision,menuLook](int id){
        if(!safe||safe->closing_||id<=0||safe->processor_.getCarveRouteRevision()!=revision||
            safe->processor_.getCarveEditDomain()!=domain||
            !safe->processor_.magneticBandModel().bands[(size_t)band].present)return;
        auto& editor=*safe;
        if(id==130)editor.processor_.removeCarve(band,slot,domain);
        else if((id>=100&&id<110)||(id>=120&&id<124)){
            const bool type=id<110;
            const bool fresh=!editor.processor_.isCarveOccupied(band,slot,domain);
            const auto key=[&](const char* field){return editor.processor_.domainCarveId(band,slot,domain,field);};
            if(type&&fresh){
                const auto b=editor.processor_.magneticBandModel().bands[(size_t)band];
                change(editor.processor_,key("hz"),(float)std::sqrt(b.left*b.right));
            }
            editor.processor_.setCarveOccupied(band,slot,domain);
            change(editor.processor_,key(type?"filter_type":"steepness"),(float)(id-(type?100:120)));
            // Type selection on an empty slot creates that exact slot. An
            // existing OFF record stays OFF until explicitly enabled.
            if(type&&fresh)change(editor.processor_,key("on"),1.f);
        }
        if(editor.node_/2==band&&editor.processor_.getCarveEditDomain()==domain)editor.selectCarveSlot(slot);
        editor.graph_.repaint();
    });
}
void BandsEditor::selectCarveSlot(int slot){
    carveSlot_=juce::jlimit(0,3,slot);
    carveFocus_[(size_t)(node_/2)][(size_t)processor_.getCarveEditDomain()]=carveSlot_;
    bindCarve();
    graph_.setPresentation(mode_,carveSlot_);
}
void BandsEditor::bindNode(int n){
    node_=juce::jlimit(0,prism::bands::v2::kNodes-1,n);
    carveSlot_=carveFocus_[(size_t)(node_/2)][(size_t)processor_.getCarveEditDomain()];
    compressorA_.reset();ratioA_.reset();detectorA_.reset();
    gainA_.reset();thresholdA_.reset();limitAmountA_.reset();monoA_.reset();
    onA_.reset();soloA_.reset();phaseA_.reset();limitA_.reset();
    const auto rid=[this](const char* suffix){
        return PRISMVSTAudioProcessor::bandTerritoryControlId(node_/2,suffix);
    };
    const auto bank=[this](const char* suffix){return processor_.editBandId(node_/2,suffix);};
    compressorA_=std::make_unique<juce::ParameterAttachment>(
        *processor_.apvts.getParameter(bank("dynamics_mode")),[this](float mode){
            compressor_.setSelectedId(juce::jlimit(1,3,juce::roundToInt(mode)),juce::dontSendNotification);
        },nullptr);
    compressor_.onChange=[this]{
        if(compressorA_&&compressor_.getSelectedId()>0)
            compressorA_->setValueAsCompleteGesture((float)compressor_.getSelectedId());
    };
    compressorA_->sendInitialUpdate();
    ratioA_=std::make_unique<ComboA>(processor_.apvts,bank("comp_ratio"),ratio_);
    detectorA_=std::make_unique<ComboA>(processor_.apvts,bank("detector"),detector_);
    gainA_=std::make_unique<SliderA>(processor_.apvts,
       bank("gain_db"),gain_);
    // Display the selected bank's actual signed parameter, never a
    // cumulative output level or stale normalized rotary position.
    gain_.setNumDecimalPlacesToDisplay(2);
    gain_.setTextValueSuffix(" dB");
    gain_.textFromValueFunction=[](double db){
        return (db>0?juce::String("+"):juce::String())+juce::String(std::abs(db)<.005?0.:db,2);
    };
    gain_.valueFromTextFunction=[](const juce::String& text){return text.getDoubleValue();};
    gain_.setDoubleClickReturnValue(true,0.);
    gain_.updateText();

    thresholdA_=std::make_unique<ExcaliburCompAttachment>(*processor_.apvts.getParameter(bank("comp_offset")),threshold_);
    threshold_.textFromValueFunction=[](double db){
        return (db>0?juce::String("+"):juce::String())+juce::String(db,1);
    };
    threshold_.valueFromTextFunction=[](const juce::String& text){return text.getDoubleValue();};
    threshold_.setNumDecimalPlacesToDisplay(1);
    threshold_.setTextValueSuffix(" dB");
    threshold_.updateText();
    limitAmountA_=std::make_unique<SliderA>(processor_.apvts,bank("limit_amount"),limitAmount_);
    const auto sw=[this](const char* field){return processor_.editBandSwitchId(node_/2,field);};
    phaseA_=std::make_unique<ButtonA>(processor_.apvts,sw("decay"),phase_);
    limitA_=std::make_unique<ButtonA>(processor_.apvts,sw("limit_on"),limit_);
    monoA_=std::make_unique<ButtonA>(processor_.apvts,sw("mono"),mono_);
    // ON/OFF issue explicit parameter commands; a ButtonAttachment would
    // also write its toggle state on click and race that command.
    soloA_=std::make_unique<ButtonA>(processor_.apvts,
        sw("solo"),solo_);
    selection_.setText("BAND "+juce::String(node_/2+1)+
        "  /  CARVE "+juce::String(carveSlot_+1),juce::dontSendNotification);
    bindCarve();
    updateBandTerritoryButtons();
}
void BandsEditor::updateCarveTightness(){
    const float tight=surgery::precision::tightnessPercent((float)carveQ_.getValue());
    juce::ignoreUnused(tight);
    const juce::String text="Q WIDTH";
    if(carveQLabel_.getText()!=text)carveQLabel_.setText(text,juce::dontSendNotification);
}
void BandsEditor::bindCarve(){
    carveFrequencyA_.reset();carveDepthA_.reset();
    carveQA_.reset();
    carveOnA_.reset();carveDynamicA_.reset();
    const int bandOrdinal=node_/2,slot=carveSlot_;
    const int filterType=juce::jlimit(0,9,juce::roundToInt(pval(processor_.apvts,processor_.editCarveId(bandOrdinal,slot,"filter_type"))));
    selection_.setText("BAND "+juce::String(bandOrdinal+1)+"  /  C"+juce::String(slot+1)+"  /  "+excalibur::precision::typeNames[(size_t)filterType],
                       juce::dontSendNotification);
    const float a=pval(processor_.apvts,PRISMVSTAudioProcessor::bandNodeId(bandOrdinal*2,"hz"));
    const float b=pval(processor_.apvts,PRISMVSTAudioProcessor::bandNodeId(bandOrdinal*2+1,"hz"));
    const double low=juce::jmax(20.0f,std::min(a,b));
    const double high=juce::jmax((float)low,std::max(a,b));
    carveFrequency_.setDoubleClickReturnValue(true,
        std::exp(std::log(low)+(slot+1.0)/5.0*std::log(high/low)));
    const auto id=[this,bandOrdinal,slot](const char* s){
        return processor_.editCarveId(bandOrdinal,slot,s);
    };
    carveFrequencyA_=std::make_unique<SurgeryLogSliderAttachment>(
        *processor_.apvts.getParameter(id("hz")),carveFrequency_,20.,20000.,.01);
    carveDepthA_=std::make_unique<ScalpelCarveGainAttachment>(
        *processor_.apvts.getParameter(id("gain_db")),*processor_.apvts.getParameter(id("depth")),carveDepth_);
    carveQA_=std::make_unique<SurgeryLogSliderAttachment>(
        *processor_.apvts.getParameter(id("q")),carveQ_,.3,96.0,.001);
    carveQ_.updateText();
    updateCarveTightness();
    carveDynamicA_=std::make_unique<ButtonA>(processor_.apvts,id("dynamic"),carveDynamic_);
    carveOn_.setButtonText("ON");
    updateCarveButtons();
    graph_.setPresentation(mode_,carveSlot_);
}
void BandsEditor::setMode(int next){
    next=next==1||next==3?next:0;
    if(next!=3)closeCustomWheel();
    const bool animate=!closing_&&next!=mode_&&getWidth()>0&&(!initialScreenChecked_||hostPresentationVisible());
    juce::Image before;
    if(animate){
        if(transition_.running){
            before=makeLowerRaster();juce::Graphics f(before);
            const auto area=scalpel::omnis::content;
            f.addTransform(juce::AffineTransform::translation(-area.getX(),-area.getY()).scaled(before.getWidth()/area.getWidth(),before.getHeight()/area.getHeight()));
            drawTransition(f,juce::Time::getMillisecondCounterHiRes());
        }
        else before=captureLower();
    }
    mode_=next;
    lookAndFeel_.setFinishEnabled(scalpel::finish::enabledForMode(mode_));
    for(int i=0;i<3;++i){
        auto& b=modeButtons_[(size_t)i];
        b.setToggleState(scalpel::reference::modePages[(size_t)i]==mode_,juce::dontSendNotification);
        b.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff182a38));
        b.setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff274960));
        b.setColour(juce::TextButton::textColourOffId,juce::Colour(0xffb7c9d8));
        b.setColour(juce::TextButton::textColourOnId,juce::Colour(0xffedf7ff));
    }
    const bool carve=mode_==1;
    for(auto* s:{&carveFrequency_,&carveDepth_,&carveQ_})s->setVisible(carve);
    for(auto* l:{&carveFrequencyLabel_,&carveDepthLabel_,&carveQLabel_})l->setVisible(carve);
    for(auto& b:carveSlotButtons_)b.setVisible(carve);
    carveOn_.setVisible(carve);carveOff_.setVisible(carve);
    carveDynamic_.setVisible(false);
    // Legacy SONAR / JUKE settings stay automatable and preset-compatible,
    // but aren't injected into the redesigned 3-control ANALYZE shelf.
    analyzerLegend_.setVisible(false);
    weatherMode_.setVisible(false);jukeMode_.setVisible(false);jukeModeLabel_.setVisible(false);reducedMotion_.setVisible(false);
    for(auto* box:{&compressor_,&ratio_})box->setVisible(mode_==0);
    for(auto* label:{&compLabel_,&ratioLabel_})label->setVisible(mode_==0);
    // Retain the legacy detector parameter for automation/preset recall only.
    // Its former 75 px control collided with the MONO switch block.
    detector_.setVisible(false);detectorLabel_.setVisible(false);
    gain_.setVisible(mode_==0);gainLabel_.setVisible(mode_==0);
    threshold_.setVisible(mode_==0);
    thresholdLabel_.setVisible(mode_==0);
    // LIMIT is a true single-button control; its old amount rotary is hidden.
    limitAmount_.setVisible(false);
    phase_.setVisible(mode_==0);
    limit_.setVisible(mode_==0);
    on_.setVisible(mode_==0);
    off_.setVisible(mode_==0);
    solo_.setVisible(mode_==0);
    mono_.setVisible(mode_==0);
    const bool analyze=mode_==3;
    analyzerDepth_.setVisible(false);
    analyzerDepthLabel_.setVisible(false);
    analyzerSlope_.setVisible(false);
    analyzerSlopeLabel_.setVisible(false);
    analyzerMemory_.setVisible(analyze);
    analyzerMemoryLabel_.setVisible(analyze);
    traceMorph_.setVisible(analyze);traceMorphLabel_.setVisible(analyze);
    displayRange_.setVisible(analyze);displayRangeLabel_.setVisible(analyze);
    heatToggle_.setVisible(analyze);
    freezeButton_.setVisible(analyze);
    for(int i=0;i<4;++i)opticalButtons_[(size_t)i].setVisible(analyze&&i!=2);
    vitalButton_.setVisible(analyze);
    selection_.setVisible(carve);
    status_.setVisible(false);
    detector_.setVisible(false);detectorLabel_.setVisible(false);
    graph_.setPresentation(mode_,carveSlot_);
    resized();
    if(animate){outgoing_=before;incoming_=captureLower();transition_.request(mode_,juce::Time::getMillisecondCounterHiRes(),reducedMotion());transitionShield_.setVisible(transition_.running);transitionShield_.toFront(false);}
    refreshEditor(true);
    repaint();
}
void BandsEditor::setSelectedEnabled(bool carve,bool enabled){
    if(carve&&enabled)processor_.setCarveOccupied(node_/2,carveSlot_,processor_.getCarveEditDomain());
    const auto id=carve?processor_.editCarveId(node_/2,carveSlot_,"on"):
                        processor_.editBandSwitchId(node_/2,"on");
    if(auto* parameter=processor_.apvts.getParameter(id)){
        const float value=enabled?1.f:0.f;
        if(parameter->convertFrom0to1(parameter->getValue())!=value){
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
            parameter->endChangeGesture();
        }
    }
    // Respond on this press, without a timer tick or another analyzer/weather
    // update on the click path. Host automation is still reconciled by timer.
    auto& on=carve?carveOn_:on_;
    auto& off=carve?carveOff_:off_;
    const bool actual=pval(processor_.apvts,id)>=.5f;
    on.setToggleState(actual,juce::dontSendNotification);
    off.setToggleState(!actual,juce::dontSendNotification);
    if(carve)updateCarveButtons();
    on.repaint();off.repaint();graph_.repaint();
}
void BandsEditor::updateCarveButtons(){
    const int type=juce::roundToInt(pval(processor_.apvts,processor_.editCarveId(node_/2,carveSlot_,"filter_type")));
    carveDepth_.setEnabled(excalibur::precision::supportsGain(type));
    for(int i=0;i<4;++i){
        auto& button=carveSlotButtons_[(size_t)i];
        button.setToggleState(i==carveSlot_,juce::dontSendNotification);
        const auto id=processor_.editCarveId(node_/2,i,"on");
        const bool activeChanged=button.getProperties().set("carve-active",pval(processor_.apvts,id)>=.5f);
        const bool occupiedChanged=button.getProperties().set("carve-occupied",processor_.isCarveOccupied(node_/2,i,processor_.getCarveEditDomain()));
        if(activeChanged||occupiedChanged)button.repaint();
    }
}
void BandsEditor::updateBandTerritoryButtons(){
    const double nowMs=juce::Time::getMillisecondCounterHiRes();
    const auto revision=processor_.getBandPeakRevision();
    const bool fresh=revision!=lastPeakRevision_;
    lastPeakRevision_=revision;
    std::array<float,7> warnings{};
    for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
        const bool selected=graph_.selectedNode()/2==bandOrdinal;
        auto& button=bandTerritoryButtons_[(size_t)bandOrdinal];
        button.setToggleState(selected,juce::dontSendNotification);
        button.advanceAura(nowMs);
        const float peakDb=processor_.getBandPeakDb(bandOrdinal);
        const bool powered=pval(processor_.apvts,"surgery_bypass")<.5f;
        const bool limit=pval(processor_.apvts,processor_.editBandSwitchId(bandOrdinal,"limit_on"))>=.5f;
        if(!powered)peakWarningUntilMs_[(size_t)bandOrdinal]=0.;
        else if(fresh&&peakDb>=-0.01f)peakWarningUntilMs_[(size_t)bandOrdinal]=nowMs+750.0;
        else if(fresh&&limit&&peakDb<=-.3f)peakWarningUntilMs_[(size_t)bandOrdinal]=0.;
        const bool peak=nowMs<peakWarningUntilMs_[(size_t)bandOrdinal];
        const float pulse=.35f+.25f*(float)std::sin(nowMs*.0043);
        warnings[(size_t)bandOrdinal]=peak?pulse:0.f;
        button.setColour(juce::TextButton::buttonOnColourId,
            peak?juce::Colour(0xffdf1715).withAlpha(pulse):territory(bandOrdinal).withAlpha(.52f));
        button.setColour(juce::TextButton::buttonColourId,
            peak?juce::Colour(0xffde1714).withAlpha(pulse):juce::Colour(0xffdbc5ac));
    }
    graph_.setPeakWarnings(warnings);
    graph_.refreshCompressorMeter();
}
void BandsEditor::setOpticalHostValue(const char* id,float value){
    if(auto* p=processor_.apvts.getParameter(id)){
        const float normalized=p->convertTo0to1(value);
        if(p->getValue()!=normalized){p->beginChangeGesture();p->setValueNotifyingHost(normalized);p->endChangeGesture();}
    }
}
void BandsEditor::finishCustomGesture(){
    if(customGestureActive_){
        customGestureActive_=false;
        if(auto* p=processor_.apvts.getParameter("analyze_custom_rgb"))p->endChangeGesture();
    }
}
void BandsEditor::closeCustomWheel(){
    finishCustomGesture();
    if(customCallout_)customCallout_->setVisible(false);
}
void BandsEditor::mouseDown(const juce::MouseEvent& event){
    if(closing_||!customCallout_||!customCallout_->isVisible())return;
    auto* target=event.eventComponent;
    if(target==customCallout_.get()||customCallout_->isParentOf(target))return;
    if(target==&opticalButtons_[3])return; // explicit CUSTOM click can reopen
    closeCustomWheel();
}
void BandsEditor::showCustomWheel(){
    if(closing_||mode_!=3||!opticalButtons_[3].isVisible())return;
    if(customCallout_&&customCallout_->isVisible()){customCallout_->toFront(false);return;}
    customCallout_.reset();
    const auto initial=static_cast<unsigned>(juce::roundToInt(pval(processor_.apvts,"analyze_custom_rgb")));
    juce::Component::SafePointer<BandsEditor> safe(this);
    auto wheel=std::make_unique<scalpel::visual2::CustomWheelComponent>(initial,
        [safe](unsigned colour){
            if(safe==nullptr||safe->closing_)return;
            if(auto* p=safe->processor_.apvts.getParameter("analyze_custom_rgb")){
                const float normalized=p->convertTo0to1(float(colour));
                if(p->getValue()!=normalized)p->setValueNotifyingHost(normalized);
            }
            safe->graph_.repaint();
        },[safe](bool begin){
            if(safe==nullptr||safe->closing_)return;
            if(!begin){safe->finishCustomGesture();return;}
            safe->finishCustomGesture();
            if(auto* p=safe->processor_.apvts.getParameter("analyze_custom_rgb")){
                p->beginChangeGesture();safe->customGestureActive_=true;
            }
        });
    // An editor-owned, non-modal popup: no nested host message loop and
    // no asynchronous CallOutBox lifetime. Logical controls remain untouched.
    const auto anchor=getLocalArea(&opticalButtons_[3],opticalButtons_[3].getLocalBounds());
    const int x=juce::jlimit(0,juce::jmax(0,getWidth()-wheel->getWidth()),anchor.getRight()-wheel->getWidth());
    const int y=juce::jlimit(0,juce::jmax(0,getHeight()-wheel->getHeight()),anchor.getY()-wheel->getHeight()-6);
    wheel->setBounds(x,y,wheel->getWidth(),wheel->getHeight());
    customCallout_=std::move(wheel);
    addAndMakeVisible(*customCallout_);
    customCallout_->toFront(false);
}
void BandsEditor::chooseOpticalCompanion(int slot,bool on){
    // Primary selection is independent of dimensional projection.
    // Explicit clicks replace the previous mode in either X-RAY state.
    if(slot==4){
        if(on)setOpticalHostValue("black_blood_enabled",0.f);
        if(!on&&juce::roundToInt(pval(processor_.apvts,"black_blood_optics"))==2)
            setOpticalHostValue("black_blood_optics",0.f);
        setOpticalHostValue("aura_color",on?1.f:0.f);
    }else if(slot==2){
        if(on){
            setOpticalHostValue("aura_color",0.f);
            if(juce::roundToInt(pval(processor_.apvts,"black_blood_optics"))==2)
                setOpticalHostValue("black_blood_optics",0.f);
        }
        setOpticalHostValue("black_blood_enabled",on?1.f:0.f);
    }else{
        setOpticalHostValue("aura_color",0.f);
        setOpticalHostValue("black_blood_enabled",0.f);
        setOpticalHostValue("black_blood_optics",(float)slot);
    }
    refreshEditor(true);
}
void BandsEditor::selectMonitorView(MonitorView view){
    // MASTER is an override, not an additional mode latch. All other
    // choices are equally exclusive and leave the master button unlit.
    monitorView_=view;
    const int domain=view==MonitorView::mid?1:view==MonitorView::side?2:0;
    // MATRIX selection controls the independent edit bank and the final
    // monitor projection, not the EQ cascade. SOLO recalls per bank.
    // Legacy selection retains its historical host-parameter route.
    if(!processor_.isPolyMatrixActive()||view==MonitorView::master)
        processor_.selectMasterMonitor(domain);
    processor_.setCarveEditDomain(view==MonitorView::master?3:domain);
    processor_.setAnalyzerDomain(domain);
    processor_.setInputAnalysis(false);
    refreshMonitorButtons();refreshEditor(true);graph_.repaint();
}
void BandsEditor::refreshMonitorButtons(){
    // Follow host routing, retaining explicit STEREO when the full domain
    // is unchanged. Returning from MID/SIDE to full defaults to MASTER.
    const int domain=processor_.getMasterDomain();
    if(processor_.isPolyMatrixActive()){
        const int logical=processor_.getCarveEditDomain();
        monitorView_=logical==3?MonitorView::master:static_cast<MonitorView>(logical+1);
    }else{
        if(domain==1)monitorView_=MonitorView::mid;
        else if(domain==2)monitorView_=MonitorView::side;
        else monitorView_=processor_.getCarveEditDomain()==0?MonitorView::stereo:MonitorView::master;
        const int logical=monitorView_==MonitorView::master?3:domain;
        if(processor_.getCarveEditDomain()!=logical)processor_.setCarveEditDomain(logical);
    }
    // In MATRIX the exclusive edit selection remains visible during
    // explicit solo. Legacy monitor indicators retain their old behavior.
    const bool audition=!processor_.isPolyMatrixActive()&&processor_.getAuditionSoloMask()!=0;
    masterLabel_.setToggleState(!audition&&monitorView_==MonitorView::master,juce::dontSendNotification);
    for(int i=0;i<3;++i)
        masterButtons_[(size_t)i].setToggleState(!audition&&monitorView_==static_cast<MonitorView>(i+1),juce::dontSendNotification);
}
void BandsEditor::timerCallback(){refreshEditor(false);}
void BandsEditor::refreshEditor(bool explicitControlAction){
    if(closing_)return;
    // Periodic work must be inert when a host hides/detaches the editor.
    // Explicit control actions still synchronize their own edit bank
    // immediately, including programmatic host/accessibility invocations.
    const bool hidden=initialScreenChecked_&&!hostPresentationVisible();
    if(hidden&&!explicitControlAction){
        if(!presentationSuspended_)suspendPresentation(juce::Time::getMillisecondCounterHiRes());
        if(getTimerInterval()<90)startTimerHz(10); // passive visibility polling only
        return;
    }
    if(!hidden&&getTimerInterval()>30)startTimerHz(60);
    if(dismissWheelPending_){dismissWheelPending_=false;closeCustomWheel();}
    refreshMonitorButtons();
    const int editDomain=processor_.getCarveEditDomain();
    const unsigned routeRevision=processor_.getCarveRouteRevision();
    if(editDomain!=boundEditDomain_||routeRevision!=boundCarveRevision_){
        // A page animation can own a screenshot of the previous bank.
        // Cancel that raster before publishing the new domain.
        transition_.running=false;outgoing_={};incoming_={};
        transitionShield_.setVisible(false);
        boundEditDomain_=editDomain;boundCarveRevision_=routeRevision;
        carveSlot_=carveFocus_[(size_t)(node_/2)][(size_t)editDomain];
        graph_.refreshCarveDomain();bindNode(node_);
    }
    const double auraNow=juce::Time::getMillisecondCounterHiRes();
    if(resizeRasterPending_&&auraNow-lastResizeMs_>=90.0){
        resizeRasterPending_=false;refreshTransitionRaster();repaint();
    }
    const bool clackReduced=reducedMotion();
    for(auto* b:{&mono_,&solo_,&phase_,&limit_,&on_,&off_,&carveOn_,&carveOff_,&heatToggle_,&freezeButton_,&vitalButton_})b->advanceClack(auraNow,clackReduced);
    for(auto& b:modeButtons_)b.advanceClack(auraNow,clackReduced);
    for(auto& b:masterButtons_)b.advanceClack(auraNow,clackReduced);
    masterLabel_.advanceClack(auraNow,clackReduced);
    refreshMonitorButtons();
    for(auto* b:{&graphPower_,&xrayButton_,&peakHold_})b->advanceClack(auraNow,clackReduced);
    for(auto& b:carveSlotButtons_)b.advanceClack(auraNow,clackReduced);
    for(int i:{0,1,3})opticalButtons_[(size_t)i].advanceClack(auraNow,clackReduced);
    // Host automation and preset recall share the same power authority.
    const bool powered=pval(processor_.apvts,"surgery_bypass")<0.5f;
    graphPower_.setToggleState(powered,juce::dontSendNotification);
    updatePowerScreen(auraNow);
    const bool transitioning=transition_.running;transition_.tick(auraNow,reducedMotion());
    transitionShield_.setVisible(transition_.running);
    if(transitioning)repaint(scalpel::omnis::Layout(getWidth(),getHeight()).physical(scalpel::omnis::content));

    const bool b=processor_.comparisonSlot()==1;
    compare_.setButtonText(b?"A / B: B":"A / B: A");
    copy_.setButtonText(b?"COPY B > A":"COPY A > B");
    const float held=processor_.getPeakHoldDb();
    juce::ignoreUnused(held);
    peakHold_.setButtonText("RESET");
    peakHold_.setToggleState(false,juce::dontSendNotification);
    const auto labelColour=scalpel::finish::text;
    for(auto* label:{&title_,&selection_,&status_,&gainLabel_,&thresholdLabel_,
                    &carveFrequencyLabel_,&carveDepthLabel_,&carveQLabel_,
                    &analyzerDepthLabel_,&analyzerSlopeLabel_,&analyzerMemoryLabel_,&analyzerLegend_,
                    &compLabel_,&ratioLabel_,&detectorLabel_,&outputLabel_})
        label->setColour(juce::Label::textColourId,labelColour);
    // Threshold remains editable while OFF without activating compression.
    threshold_.setEnabled(true);
    // DECAY is an independent armed request, not an activity meter.
    // Frequency, domain and signal eligibility belong to the audio engine.
    const auto layout=processor_.magneticBandModel();
    const auto& phaseBand=layout.bands[(size_t)(node_/2)];
    const bool trackAvailable=phaseBand.present;
    const bool trackRequested=pval(processor_.apvts,
        processor_.editBandSwitchId(node_/2,"decay"))>=.5f;
    phase_.setEnabled(trackAvailable);
    phase_.setToggleState(trackAvailable&&trackRequested,juce::dontSendNotification);
    // Button hover remains empty under the protected no-tooltip contract.
thresholdLabel_.setText("COMP CONTROL",
                            juce::dontSendNotification);
    updateBandTerritoryButtons();
    updateCarveTightness();
    updateCarveButtons();
    // The full frequency dial preserves parked values during geometry edits.
    carveOn_.setButtonText("ON");
    const bool bandOn=pval(processor_.apvts,
        processor_.editBandSwitchId(node_/2,"on"))>=.5f;
    on_.setToggleState(bandOn,juce::dontSendNotification);
    off_.setToggleState(!bandOn,juce::dontSendNotification);
    const bool carveOn=pval(processor_.apvts,
        processor_.editCarveId(node_/2,carveSlot_,"on"))>=.5f;
    carveOn_.setToggleState(carveOn,juce::dontSendNotification);
    carveOff_.setToggleState(!carveOn,juce::dontSendNotification);
    heatToggle_.setButtonText("HEAT MAP");
    graph_.setPresentation(mode_,carveSlot_);
    std::array<float,PRISMVSTAudioProcessor::labBars> bars{},peaks{};
    // The exclusive monitor selector owns button states. Editing focus
    // alone must never light another monitor control.
    // Follow the validated routing snapshot; rejected automation must not
    // project a different analyzer domain than the accepted band layout.
    processor_.setAnalyzerDomain(processor_.isPolyMatrixActive()?
        (editDomain==3?0:editDomain):processor_.getMasterDomain());
    const bool xray=pval(processor_.apvts,"scalpel_xray")>=0.5f;
    graph_.setXray(xray);
    const bool blood=pval(processor_.apvts,"black_blood_enabled")>=.5f;
    graph_.setBlackBlood(blood);
    const int optical=juce::jlimit(0,3,juce::roundToInt(pval(processor_.apvts,"black_blood_optics")));
    graph_.setOpticalMode(optical);
    const bool rawHeat=pval(processor_.apvts,"aura_color")>=.5f;
    const auto companion=scalpel::optics::resolveCompanion(false,rawHeat,blood,optical);
    if(companion.selected!=3||mode_!=3)closeCustomWheel();
    heatToggle_.setToggleState(companion.heat,juce::dontSendNotification);
    vitalButton_.setToggleState(companion.liquid,juce::dontSendNotification);
    for(int i:{0,1,3})opticalButtons_[(size_t)i].setToggleState(i==companion.selected,juce::dontSendNotification);
    if(hidden)return; // explicit control synchronization never renders a detached analyzer
    int measuredDomain=0;
    scalpel::analysis::AnalyzerFrameContext frameContext;
    processor_.copyPrismLabBars(bars,peaks,measuredDomain,&frameContext);
    graph_.beginVisualFrame(true);
    graph_.updateAnalyzer(bars,peaks,measuredDomain,&frameContext);
    const auto location=getScreenPosition();
    symbiote_.update(location.x,location.y,auraNow);
    const float ox=float(symbiote_.x.position),oy=float(symbiote_.y.position);
    graph_.setOpticalInertia(ox,oy);
    const double now=juce::Time::getMillisecondCounterHiRes()/1000.;
    const double elapsed=weatherTick_>0?now-weatherTick_:1./60.;weatherTick_=now;
    surgery::weather::Snapshot weatherSnapshot;
    const bool newWeather=processor_.readWeather(weatherSnapshot)&&frameContext.current&&
        frameContext.layoutKnown&&frameContext.validity!=scalpel::analysis::RoutingValidity::mixed&&
        weatherSnapshot.analyzerEpoch==frameContext.epoch&&
        weatherSnapshot.analyzerRoutingToken==frameContext.routing.token&&
        frameContext.routing.soloMask()==processor_.getAuditionSoloMask()&&
        frameContext.layout==scalpel::analysis::AnalyzerLayout::from(processor_.magneticBandModel());
    constexpr int style=7; // Standard+ is the only active SONAR mode.
    const int juke=juce::roundToInt(pval(processor_.apvts,"juke_mode"));
    const bool sonar=pval(processor_.apvts,"aura_color")>=.5f,reduced=pval(processor_.apvts,"sonar_reduced_motion")>=.5f;
    if(weatherMode_.getSelectedId()!=style+1)weatherMode_.setSelectedId(style+1,juce::dontSendNotification);
    graph_.updateReactiveMaterial(bars,frameContext,companion.selected==1,reduced);
    graph_.updatePhantomMotion(bars,frameContext,companion.selected==0,reduced,
        newWeather&&weatherSnapshot.analyzerFirst==frameContext.first?weatherSnapshot.transient:0.f);
    graph_.updateWeather(newWeather?&weatherSnapshot:nullptr,elapsed,(sonar&&style>0)||juke<5||blood||companion.selected==1||companion.selected==3,reduced,pval(processor_.apvts,"aura_memory"),sonar?style:0);
    graph_.endVisualFrame(auraNow);
    // TRACE is independent of weather and static rotary controls.
    const auto state=processor_.getBandsMeter();
    const juce::String status=
        "IN "+juce::String(processor_.getInputPeakDb(),1)+" dBFS  /  OUT "+
        juce::String(processor_.getPeakDb(),1)+" dBFS  /  CORR "+
        juce::String(state.correlation,2)+"  /  BAND GR "+
        juce::String(state.largestGrDb,1)+" dB";
    if(mode_==3){
        const auto metrics=graph_.spectralMetrics();
        const juce::String line=metrics.signalPresent?
            "PEAK "+hzText(metrics.loudestHz)+" Hz  /  "+
            juce::String(metrics.loudestDb,1)+" dBFS  /  CENTROID "+
            hzText(metrics.approximateCentroidHz)+" Hz":
            "SIGNAL BELOW DISPLAY RANGE";
        status_.setText(line,juce::dontSendNotification);
    } else status_.setText(status,juce::dontSendNotification);
}
void BandsEditor::paint(juce::Graphics& g){
    if(closing_)return;
    // Match the chassis perimeter instead of exposing a black halo when
    // hosts deliver a transient or noncanonical editor aspect ratio.
    g.fillAll(scalpel::omnis::edgeColour());
    // Cache in physical pixels. Crossing a DPI boundary or changing host UI
    // scale rebuilds the surface even when logical editor dimensions match.
    const float dpi=juce::jlimit(.5f,4.f,g.getInternalContext().getPhysicalPixelScaleFactor());
    const int pw=juce::roundToInt(getWidth()*dpi),ph=juce::roundToInt(getHeight()*dpi);
    const bool sizeChanged=rackBackground_.getWidth()!=pw||rackBackground_.getHeight()!=ph;
    if(!rackBackground_.isValid()||backgroundScale_!=dpi||(sizeChanged&&!resizeRasterPending_)){
        rackBackground_=juce::Image(juce::Image::RGB,pw,ph,false,juce::SoftwareImageType{});
        juce::Graphics background(rackBackground_);
        background.fillAll(scalpel::omnis::edgeColour());
        background.addTransform(juce::AffineTransform::scale(dpi));
        paintRack(background);backgroundMode_=mode_;backgroundScale_=dpi;
    }
    g.setOpacity(1.f);g.drawImage(rackBackground_,getLocalBounds().toFloat());
    // A visual separation from Surgery EQ is intentional: its external
    // cyan/purple JUKE rails are not part of Scalpel's 1980s hardware face.
}
void BandsEditor::resized(){
    if(closing_)return;
    dismissWheelPending_=true; // do not notify host from a synchronous native resize
    // Reuse the last raster during a live drag; vectors/hit targets relayout
    // immediately. Rebuild once at the final physical size after 90 ms idle.
    lastResizeMs_=juce::Time::getMillisecondCounterHiRes();resizeRasterPending_=true;
    layoutRack();repaint();
}

void BandsEditor::suspendPresentation(double now){
    const bool powered=pval(processor_.apvts,"surgery_bypass")<.5f;
    if(!presentationSuspended_){
        scalpel::lifecycle::trace("editor presentation suspend begin",this);
        presentationSuspended_=true;
        transition_.running=false;outgoing_={};incoming_={};
        transitionShield_.setVisible(false);
        closeCustomWheel();
        symbiote_={};
        weatherTick_=0.;
        scalpel::lifecycle::trace("editor presentation suspend complete",this);
    }
    // A host can hide/detach before destroying the editor. Settle cosmetics
    // locally, even if bypass automation changes while no window exists.
    powerScreen_.reset(powered,now);
    graph_.cancelPresentation(powered);
}
bool BandsEditor::hostPresentationVisible() const {
    if(!isShowing())return false;
#if JUCE_WINDOWS
    // Read-only host HWND inspection. No window subclass, hook, message
    // interception, foreground activation, or peer ownership transfer.
    // Native parents may minimize/hide without a JUCE visibility callback.
    if(auto* peer=getPeer()){
        const auto hwnd=static_cast<HWND>(peer->getNativeHandle());
        if(hwnd){
            const auto root=GetAncestor(hwnd,GA_ROOT);
            if(!IsWindowVisible(hwnd)||(root&&IsIconic(root)))return false;
        }
    }
#endif
    return true;
}
void BandsEditor::hostVisibilityChanged(){
    if(!screenReady_||closing_)return;
    // A synchronous host hierarchy callback may hold wrapper/window locks.
    // Only arrange a future normal UI tick; do not call parameters, dispatch
    // focus changes, release graphics or animate from inside the callback.
    if(getTimerInterval()!=16)startTimerHz(60);
}
void BandsEditor::visibilityChanged(){hostVisibilityChanged();}
void BandsEditor::parentHierarchyChanged(){hostVisibilityChanged();}
void BandsEditor::updatePowerScreen(double now){
    if(closing_)return;
    const bool visible=hostPresentationVisible();
    if(initialScreenChecked_&&!visible){
        if(!presentationSuspended_)suspendPresentation(now);
        return;
    }
    const bool powered=pval(processor_.apvts,"surgery_bypass")<0.5f;
    if(visible&&presentationSuspended_){
        presentationSuspended_=false;
        powerScreen_.reset(powered,now);
        graph_.cancelPresentation(powered);
        graph_.repaint();
    }
    // First visible frame starts boot; later rising edges while visible
    // remain the explicit power ritual. Native hide/restore is not bypass.
    if(!initialScreenChecked_&&visible){
        initialScreenChecked_=true;
        if(powered)powerScreen_.beginBoot(now);
    }
    const auto frame=powerScreen_.update(now,powered);
    graph_.setScreenPowered(powered);
    graph_.setBootProgress(frame.brandVisible?frame.brandProgress:-1.);
    graph_.setDisplayVisibility(frame.graphVisibility);
}
bool BandsEditor::reducedMotion() const {
    // Existing visual preference remains authoritative; it is already host/preset synchronized.
    return pval(processor_.apvts,"sonar_reduced_motion")>=.5f;
}
void BandsEditor::paintRack(juce::Graphics& g){
    juce::Graphics::ScopedSaveState saved(g);
    g.addTransform(scalpel::omnis::Layout(getWidth(),getHeight()).transform());
    scalpel::omnis::chassis(g);
}
void BandsEditor::layoutRack(){
    using namespace scalpel::omnis;
    const Layout l(getWidth(),getHeight());
    for(auto* child:getChildren())if(child!=customCallout_.get())child->setTransform(l.transform());
    // C01 is authored in the protected 1120-wide grid. Keep its native bounds
    // and scale; only vertically register the strip to OMNIS. No resampling redesign.
    const float cs=l.scale*1280.f/1120.f;
    const float stripOffset=l.oy+111.f*l.scale-100.5f*cs;
    for(int i=0;i<7;++i){auto& b=bandTerritoryButtons_[(size_t)i];b.setBounds(scalpel::reference::band(i));b.setTransform(juce::AffineTransform::scale(cs).translated(l.ox,stripOffset));}
    graph_.setBounds(analyzer.toNearestInt());
    for(int i=0;i<3;++i){modeButtons_[(size_t)i].setBounds(scalpel::reference::tab(scalpel::reference::modePages[(size_t)i]));masterButtons_[(size_t)i].setBounds(scalpel::reference::masterButton(i));}
    masterLabel_.setBounds(21,160,89,30);graphPower_.setBounds(33,394,64,34);graphPower_.toFront(false);
    xrayButton_.setBounds(1084,190,124,34);peakHold_.setBounds(1084,362,124,34);
    outputLabel_.setBounds(1084,296,124,18);
    output_.setBounds(1084,315,124,42);
    output_.toFront(false);outputLabel_.toFront(false);
    // Integer native hit rectangles with fractional logical translation retain the
    // accepted centers; body and hit testing use the same component transform.
    const auto place=[&](juce::Component& c,juce::Rectangle<float> r){
        const auto bounds=r.toNearestInt();c.setBounds(bounds);
        c.setTransform(juce::AffineTransform::translation(r.getX()-bounds.getX(),r.getY()-bounds.getY()).followedBy(l.transform()));
    };
    place(on_,controls::power(false));place(off_,controls::power(true));
    place(carveOn_,controls::power(false));place(carveOff_,controls::power(true));
    const auto labelAt=[](juce::Label& label,float x,float baseline,float width,float size){
        const auto r=juce::Rectangle<float>(x-width*.5f,baseline-20.f,width,26).toNearestInt();
        label.setBounds(r);label.getProperties().set("aura-baseline",baseline-r.getY());label.getProperties().set("aura-size",size);
    };
    const auto dial=[&](juce::Slider& s,juce::Label& label,int x){
        s.setBounds(controls::dial(x));labelAt(label,(float)x,controls::labelBaseline,220,11);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow,false,controls::dialWidth,controls::textboxHeight);
    };
    dial(gain_,gainLabel_,328);dial(threshold_,thresholdLabel_,518);
    dial(carveFrequency_,carveFrequencyLabel_,340);dial(carveDepth_,carveDepthLabel_,568);dial(carveQ_,carveQLabel_,796);
    dial(analyzerMemory_,analyzerMemoryLabel_,340);
    dial(traceMorph_,traceMorphLabel_,568);dial(displayRange_,displayRangeLabel_,796);
    for(int i=0;i<2;++i){
        const auto body=controls::carousel(i!=0);
        const auto hit=body.withSizeKeepingCentre(std::ceil(body.getWidth()),std::ceil(body.getHeight()));
        place(i?static_cast<juce::Component&>(ratio_):static_cast<juce::Component&>(compressor_),hit);
        labelAt(i?ratioLabel_:compLabel_,body.getCentreX(),body.getY()-8.f,controls::carouselWidth,controls::carouselLabelFont);
    }
    const std::array<juce::Button*,4> b{&mono_,&solo_,&phase_,&limit_};
    for(int i=0;i<4;++i){place(carveSlotButtons_[(size_t)i],controls::function(i));place(*b[(size_t)i],controls::function(i));}
    // Captain WP09D.55: swap physical positions, not saved optical mode IDs.
    for(int i=0;i<4;++i)if(i!=2)place(opticalButtons_[(size_t)i],controls::function(i==0?2:i));
    place(vitalButton_,controls::function(0));
    selection_.setBounds(42,540,190,20);
    place(heatToggle_,controls::power(false));place(freezeButton_,controls::power(true));
    transitionShield_.setBounds(content.getSmallestIntegerContainer());transitionShield_.toFront(false);
    title_.setVisible(false);
}
juce::Point<int> BandsEditor::lowerRasterSize() const {
    const scalpel::omnis::Layout layout(getWidth(),getHeight());
    const float dpi=juce::jlimit(.5f,4.f,juce::jmax(backgroundScale_,juce::Component::getApproximateScaleFactorForComponent(this)));
    return {(int)std::ceil(scalpel::omnis::content.getWidth()*layout.scale*dpi),
            (int)std::ceil(scalpel::omnis::content.getHeight()*layout.scale*dpi)};
}
juce::Image BandsEditor::makeLowerRaster() const {
    const auto size=lowerRasterSize();return juce::Image(juce::Image::ARGB,size.x,size.y,true,juce::SoftwareImageType{});
}
void BandsEditor::refreshTransitionRaster(){
    if(!transition_.running||resizeRasterPending_)return;
    const auto size=lowerRasterSize();
    if(incoming_.getWidth()==size.x&&incoming_.getHeight()==size.y)return;
    incoming_=captureLower();
    if(outgoing_.isValid())outgoing_=outgoing_.rescaled(size.x,size.y,juce::Graphics::highResamplingQuality);
}
juce::Image BandsEditor::captureLower(){
    using namespace scalpel::omnis;
    const Layout layout(getWidth(),getHeight());
    auto image=makeLowerRaster();const float raster=image.getWidth()/content.getWidth();
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::translation(-content.getX(),-content.getY()).scaled(image.getWidth()/content.getWidth(),image.getHeight()/content.getHeight()));
    for(auto* c:getChildren())if(c!=&transitionShield_&&c!=customCallout_.get()&&c->isVisible()&&c->getY()>=537){
        const auto snap=c->createComponentSnapshot(c->getLocalBounds(),true,raster);
        const auto logical=c->getBounds().toFloat().transformedBy(c->getTransform()).transformedBy(layout.transform().inverted());
        g.drawImage(snap,logical);
    }
    return image;
}
void BandsEditor::drawTransition(juce::Graphics& g,double now){
    using namespace scalpel::omnis;
    const auto& image=transition_.incoming(now)?incoming_:outgoing_;
    if(!image.isValid())return;
    const float extent=(float)transition_.extent(now);
    const float distortion=1.f-extent;
    for(int i=0;i<5;++i){
        juce::Graphics::ScopedSaveState saved(g);
        const float sliceHeight=content.getHeight()/5.f;
        auto slice=content.withY(content.getY()+i*sliceHeight).withHeight(sliceHeight);
        // Five bounded content slices: stationary navigation and analyzer.
        g.reduceClipRegion(slice.toNearestInt());
        const float shear=std::sin((float)i*1.7f)*distortion*54.f;
        g.setOpacity(.32f+.68f*extent);
        g.drawImageTransformed(image,juce::AffineTransform::scale(content.getWidth()*extent/image.getWidth(),content.getHeight()/image.getHeight()).translated(content.getX()+content.getWidth()*.5f*(1-extent)+std::abs(shear),content.getY()));
    }
    if(distortion>0){g.setColour(juce::Colours::white.withAlpha(.39f*distortion));g.fillRect(content.getCentreX()-.5f,content.getY()+14.f,1.f,content.getHeight()-28.f);}
}
void BandsEditor::paintOverChildren(juce::Graphics& g){
    if(closing_||presentationSuspended_||!transition_.running)return;
    refreshTransitionRaster();
    juce::Graphics::ScopedSaveState saved(g);g.addTransform(scalpel::omnis::Layout(getWidth(),getHeight()).transform());
    g.reduceClipRegion(scalpel::omnis::content.toNearestInt());
    scalpel::omnis::material(g,scalpel::omnis::touchscreen,scalpel::omnis::touchMaterial,12);
    scalpel::omnis::material(g,scalpel::omnis::touchInner,scalpel::omnis::touchMaterial,8);
    drawTransition(g,juce::Time::getMillisecondCounterHiRes());
}

