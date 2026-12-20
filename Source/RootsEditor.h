#pragma once
#include "ScalpelSacredPrepared.h"
#include "ScalpelVisual2Native.h"
#include "ScalpelHeartbeat.h"
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "ExcaliburDynamicsControl.h"
#include "SurgerySpectrumFill.h"
#include "SurgeryWeatherField.h"
#include "SurgeryStormChassis.h"
#include "SurgeryVisualModes.h"
#include "SurgeryLookAndFeel.h"
#include "SurgeryHeaderLayout.h"
#include "SurgeryNodeFocus.h"
#include "SurgeryPrecision.h"
#include "SurgeryLogSliderAttachment.h"
#include "SurgeryCalibratedSliders.h"
#include "SurgeryResponse.h"
#include "SurgeryAnalysis.h"
#include "ScalpelMercuryField.h"
#include "ScalpelBlackBlood.h"
#include "ScalpelTemporalAnatomy.h"
#include "ScalpelOpticalCompanion.h"
#include "ScalpelWrappedRaster.h"
#include "ScalpelMatrixGrid.h"
#include "ScalpelFluid3D.h"
#include "ScalpelBandModel.h"
#include "ScalpelAuraPlush.h"
#include <array>
#include <functional>
#include <memory>

// The legacy cut remains readable/automatable until this point is edited.
class ScalpelCarveGainAttachment final : private juce::Slider::Listener {
public:
    ScalpelCarveGainAttachment(juce::RangedAudioParameter& gain,
                               juce::RangedAudioParameter& depth,juce::Slider& slider)
        : slider_(slider),
          signedGain_(gain,[this](float value){gain_=value;refresh();},nullptr),
          legacyCut_(depth,[this](float value){cut_=value;refresh();},nullptr) {
        slider_.setRange(-40.0,40.0,0.01);
        legacyCut_.sendInitialUpdate();
        signedGain_.sendInitialUpdate();
        slider_.addListener(this);
    }
    ~ScalpelCarveGainAttachment() override {
        slider_.removeListener(this);
        if(dragging_)signedGain_.endGesture();
    }
private:
    void refresh() {
        if(!writing_)slider_.setValue(gain_!=0.0f?gain_:-cut_,juce::dontSendNotification);
    }
    void sliderValueChanged(juce::Slider*) override {
        const juce::ScopedValueSetter<bool> writing(writing_,true);
        const float value=(float)slider_.getValue();
        if(dragging_)signedGain_.setValueAsPartOfGesture(value);
        else signedGain_.setValueAsCompleteGesture(value);
        if(cut_!=0.0f)legacyCut_.setValueAsCompleteGesture(0.0f);
    }
    void sliderDragStarted(juce::Slider*) override {dragging_=true;signedGain_.beginGesture();}
    void sliderDragEnded(juce::Slider*) override {signedGain_.endGesture();dragging_=false;}
    juce::Slider& slider_;
    bool dragging_=false,writing_=false;
    float gain_=0.0f,cut_=0.0f;
    juce::ParameterAttachment signedGain_,legacyCut_;
};

// Invert the physical control, not merely its printed value. Legacy host
// automation and presets retain their original numeric interpretation.
class ExcaliburCompAttachment final : private juce::Slider::Listener {
public:
    ExcaliburCompAttachment(juce::RangedAudioParameter& p,juce::Slider& s)
        :slider_(s),attachment_(p,[this](float value){
            slider_.setValue(excalibur::dynamics::displayFromLegacy(value),juce::dontSendNotification);
        },nullptr){
        slider_.setRange(-9.,9.,.1);
        slider_.setDoubleClickReturnValue(true,0.);
        attachment_.sendInitialUpdate();slider_.addListener(this);
    }
    ~ExcaliburCompAttachment() override {slider_.removeListener(this);if(dragging_)attachment_.endGesture();}
private:
    void sliderValueChanged(juce::Slider*) override {
        const float v=(float)excalibur::dynamics::legacyFromDisplay(slider_.getValue());
        if(dragging_)attachment_.setValueAsPartOfGesture(v);else attachment_.setValueAsCompleteGesture(v);
    }
    void sliderDragStarted(juce::Slider*) override {if(!dragging_){dragging_=true;attachment_.beginGesture();}}
    void sliderDragEnded(juce::Slider*) override {if(dragging_){attachment_.endGesture();dragging_=false;}}
    juce::Slider& slider_;bool dragging_=false;juce::ParameterAttachment attachment_;
};

class BandSelectorButton final : public juce::TextButton {
public:
    BandSelectorButton(){juce::ignoreUnused(scalpel::aura::Images::get());}
    std::function<void()> onContext;
    void mouseDown(const juce::MouseEvent& event) override {
        if(event.mods.isPopupMenu()) {
            if(onContext)onContext();
            return;
        }
        juce::TextButton::mouseDown(event);
    }
    // Called only by the existing editor scheduler. Presentation has no click
    // callback and no authority over the graph's selected band.
    void advanceAura(double nowMs){
        const bool wasMoving=travel_.active(lastFrameMs_);
        travel_.retarget(scalpel::aura::targetTravel(auraState()),nowMs);
        if(wasMoving||travel_.active(nowMs))repaint();
        lastFrameMs_=nowMs;
    }
    float auraTravel(double nowMs) const noexcept {return travel_.sample(nowMs);}
protected:
    void buttonStateChanged() override {
        juce::TextButton::buttonStateChanged();
        travel_.retarget(scalpel::aura::targetTravel(auraState()),juce::Time::getMillisecondCounterHiRes());
        repaint();
    }
    void paintButton(juce::Graphics& g,bool over,bool down) override {
        const int band=scalpel::finish::bandKeyIndex(getButtonText());
        if(band<0){juce::TextButton::paintButton(g,over,down);return;}
        scalpel::aura::draw(g,getLocalBounds().toFloat(),band,
            scalpel::aura::state(isEnabled(),down,getToggleState(),over),
            travel_.sample(juce::Time::getMillisecondCounterHiRes()));
        // Selection is communicated by the registered C01 asset, never
        // an unrelated white rectangle. Keep the keyboard focus behavior.
    }
private:
    scalpel::aura::State auraState() const noexcept {
        return scalpel::aura::state(isEnabled(),isDown(),getToggleState(),isOver());
    }
    scalpel::aura::Travel travel_;
    double lastFrameMs_=0.0;
};

// OMNIS PLUSH CLACK: only explicitly approved switch instances use this renderer.
class OmnisClackButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    std::function<void()> onContext;
    void mouseDown(const juce::MouseEvent& e) override {
        contextPress_=bool(onContext)&&e.mods.isPopupMenu();
        if(contextPress_){onContext();return;}
        juce::TextButton::mouseDown(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if(contextPress_){contextPress_=false;return;}
        juce::TextButton::mouseUp(e);
    }
    void advanceClack(double now,bool reduced){
        reduced_=reduced;
        if(!isVisible()||!isEnabled()){motion_.reset(false,now);recall_.clear(now);}
        else motion_.target(isDown(),now,reduced_);
        if(reduced_)recall_.clear(now);
        const auto value=motion_.sample(now),confirmation=recall_.sample(now);
        if(value!=last_||confirmation!=lastConfirmation_){last_=value;lastConfirmation_=confirmation;repaint();}
    }
    void confirmRecall(){
        const auto now=juce::Time::getMillisecondCounterHiRes();
        recall_.trigger(now,motion_.started+scalpel::omnis::ClackMotion::engagement,reduced_);
        repaint();
    }
protected:
    void buttonStateChanged() override {
        juce::TextButton::buttonStateChanged();
        advanceClack(juce::Time::getMillisecondCounterHiRes(),reduced_);
        repaint();
    }
    void paintButton(juce::Graphics& g,bool over,bool down) override {
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const auto t=getButtonText();
        const bool analyze=t=="HEAT MAP"||t=="FREEZE"||t=="RESUME";
        const bool heat=t=="HEAT MAP";
        if(analyze&&(!glyph_.isValid()||heat!=glyphHeat_)){glyph_=scalpel::omnis::analyzeCommandGlyph(heat);glyphHeat_=heat;}
        scalpel::omnis::oled(g,*this,over,down,motion_.sample(now),recall_.sample(now),analyze?&glyph_:nullptr);
    }
private:
    juce::Image glyph_;bool glyphHeat_=false;
    scalpel::omnis::ClackMotion motion_;
    scalpel::omnis::RecallMotion recall_;
    double last_=0.,lastConfirmation_=0.;bool reduced_=false,contextPress_=false;
};

// A touch-first rotary carousel: arrows, wheel, keyboard and horizontal swipe
// all edit the existing ComboBox selection without opening a dropdown.  The
// APVTS attachment remains authoritative, so automation and preset recall are
// unchanged while the control behaves like the approved OLED interface.
class ScalpelCarouselComboBox final : public juce::ComboBox {
public:
    ScalpelCarouselComboBox(){setWantsKeyboardFocus(true);}
    void mouseDown(const juce::MouseEvent& event) override {
        grabKeyboardFocus();
        dragOrigin_=event.position.x;dragIndex_=getSelectedItemIndex();lastDragStep_=0;
        if(event.position.x<getWidth()*.24f)step(-1);
        else if(event.position.x>getWidth()*.76f)step(1);
        dragIndex_=getSelectedItemIndex();
    }
    void mouseDrag(const juce::MouseEvent& event) override {
        const int dragStep=juce::roundToInt((dragOrigin_-event.position.x)/32.f);
        if(dragStep!=lastDragStep_){setIndex(dragIndex_+dragStep);lastDragStep_=dragStep;}
    }
    void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails& wheel) override {
        const float delta=std::abs(wheel.deltaX)>std::abs(wheel.deltaY)?wheel.deltaX:wheel.deltaY;
        if(std::abs(delta)>.001f)step(delta>0.f?-1:1);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if(key==juce::KeyPress::leftKey||key==juce::KeyPress::upKey){step(-1);return true;}
        if(key==juce::KeyPress::rightKey||key==juce::KeyPress::downKey){step(1);return true;}
        return juce::ComboBox::keyPressed(key);
    }
private:
    void setIndex(int index){
        if(getNumItems()>0)setSelectedItemIndex(juce::jlimit(0,getNumItems()-1,index),juce::sendNotificationSync);
    }
    void step(int direction){setIndex(getSelectedItemIndex()+direction);}
    float dragOrigin_=0.f;int dragIndex_=0,lastDragStep_=0;
};

// Retained parameter values preserve host/project compatibility. The only
// visible choice and active presentation are Standard+.
class SurgeryVisualChoiceAttachment final {
public:
    SurgeryVisualChoiceAttachment(juce::RangedAudioParameter& parameter,juce::RangedAudioParameter& legacy,juce::ComboBox& box)
        : box_(box),legacy_(legacy),attachment_(parameter,[this](float){box_.setSelectedId(8,juce::dontSendNotification);},nullptr) {
        attachment_.sendInitialUpdate();
        box_.onChange=[this]{legacy_.beginChangeGesture();legacy_.setValueNotifyingHost(0);legacy_.endChangeGesture();attachment_.setValueAsCompleteGesture((float)(box_.getSelectedId()-1));};
    }
    ~SurgeryVisualChoiceAttachment(){box_.onChange=nullptr;}
private:
    juce::ComboBox& box_;juce::RangedAudioParameter& legacy_;juce::ParameterAttachment attachment_;
};

class XrayModeButton final : public juce::TextButton {
public:
    XrayModeButton():juce::TextButton("X-RAY"){}
    std::function<void()> onContext;
    void mouseDown(const juce::MouseEvent& e) override {
        contextPress_=e.mods.isPopupMenu();
        if(contextPress_){if(onContext)onContext();return;}
        juce::TextButton::mouseDown(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if(contextPress_){contextPress_=false;return;}
        juce::TextButton::mouseUp(e);
    }
private: bool contextPress_=false;
};
class BandsGraph final : public juce::Component {
public:
    explicit BandsGraph(PRISMVSTAudioProcessor& owner);
    ~BandsGraph() override;
    void paint(juce::Graphics&) override;
    std::uint64_t paintedFrames() const noexcept {return paintedFrames_;}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails&) override;
    void updateAnalyzer(const std::array<float,PRISMVSTAudioProcessor::labBars>&,
                        const std::array<float,PRISMVSTAudioProcessor::labBars>&,
                        int measuredDomain=-1,
                        const scalpel::analysis::AnalyzerFrameContext* context=nullptr);
    void updateWeather(const surgery::weather::Snapshot*,double elapsed,bool active,bool reduced,double memory,int style=1);
    void updateReactiveMaterial(const std::array<float,PRISMVSTAudioProcessor::labBars>&,const scalpel::analysis::AnalyzerFrameContext&,bool selected,bool reduced);
    void updatePhantomMotion(const std::array<float,PRISMVSTAudioProcessor::labBars>&,const scalpel::analysis::AnalyzerFrameContext&,bool selected,bool reduced,float transient);
    const surgery::weather::Meaning& weatherMeaning() const noexcept {return weatherInterpretation_.state();}
    const surgery::weather::Snapshot& weatherMeasured() const noexcept {return weatherInterpretation_.measured();}
    // The parameter is authoritative even before the next UI timer tick.
    // This matters if HEAT MAP is disabled while the graph is frozen or the
    // host is blocking repaints: OFF must never report itself as still ON.
    bool weatherActive() const noexcept {
        const auto* enabled=processor_.apvts.getRawParameterValue("aura_color");
        return weatherActive_&&enabled&&enabled->load(std::memory_order_relaxed)>=0.5f;
    }
    const surgery::weather::Field& weatherField() const noexcept {return weatherField_;}
    std::function<void(int)> onSelectNode;
    std::function<void(int)> onSelectCarve;
    int selectedNode() const noexcept{return selected_;}
    // Authoritative screen-space union used by the actual spectral compositor.
    juce::RectangleList<int> soloSpectrumRegions(const scalpel::bands::Model&,unsigned mask) const;
    // Actual display coordinate used by rendering and pointer hit testing.
    juce::Point<float> magnetDisplayPoint(int node) const {return boundaryPoint(juce::jlimit(0,13,node),loadBandModel());}
    void selectNode(int node);
    void showBandTerritoryMenu(int bandOrdinal,juce::Component& button);
    // Shared right-click command for a numbered button or graph menu.
    bool restoreBandFromMenu(int bandOrdinal,double graphHz=0.);
    bool canRestoreBandFromMenu(int bandOrdinal,double graphHz=0.) const;
    void appendMissingBandMenu(juce::PopupMenu&,double graphHz) const;
    bool toggleBandMuteFromMenu(int bandOrdinal);
    bool setBandDomainFromMenu(int bandOrdinal,int domain);
    surgery::SpectralSnapshot spectralMetrics() const noexcept {
        return surgery::summarizeSpectrum(bands_);
    }
    void clearPeakReadouts() noexcept { peakReadouts_.fill(-144.f); repaint(); }
    void setFrozen(bool frozen) noexcept {
        if(frozen_!=frozen){frozen_=frozen;mercuryPaintCount_=0;}
        repaint();
    }
    bool isFrozen() const noexcept {return frozen_;}
    void setDisplayVisibility(double v){if(displayVisible_!=v){displayVisible_=v;repaint();}}
    void setScreenPowered(bool powered);
    void beginVisualFrame(bool limit) noexcept {deferVisualPaint_=limit;}
    void endVisualFrame(double now);
    void requestVisualPaint();
    void setOpticalInertia(float x,float y) {
        const auto quantize=[](float v){return std::round(v*20.f)*.05f;};
        x=quantize(x);y=quantize(y);
        if(opticalX_!=x||opticalY_!=y){opticalX_=x;opticalY_=y;requestVisualPaint();}
    }
    void setBootProgress(double p){if(bootProgress_!=p){bootProgress_=p;repaint();}}
    // Read-only message-thread diagnostics; the native test cannot force a screen state.
    double bootProgressForDiagnostics() const noexcept {return bootProgress_;}
    double screenVisibilityForDiagnostics() const noexcept {return displayVisible_;}
    // Host close/detach is not an animated hardware power operation.
    void cancelPresentation(bool powered) noexcept;
    void prepareForClose();
    void setOpticalMode(int mode) {
        mode=juce::jlimit(0,3,mode);
        if(opticalMode_!=mode){opticalMode_=mode;mercuryPaintCount_=0;repaint();}
    }
    int opticalMode() const noexcept{return opticalMode_;}
    void setXray(bool active) {
        if(xrayActive_!=active){xrayActive_=active;repaint();}
    }
    bool xrayActive() const noexcept{return xrayActive_;}
    // Read-only diagnostic snapshot of the pre-trace material bitmap.
    juce::Image materialSnapshotForDiagnostics() const {return mercuryMaterial_.createCopy();}
    // Actual rendered CARVE-only raster, independent of audio FFT/material.
    juce::Image carveOverlayForDiagnostics() const {return responseOverlay_.createCopy();}
    bool blackBloodActive() const noexcept{return bloodActive_;}
    void setBlackBlood(bool active){
        if(bloodActive_!=active){
            bloodActive_=active;mercuryPaintCount_=0;
            if(!active){mercury3D_.reset();blood_.clear();}
            repaint();
        }
    }
    void setPeakWarnings(const std::array<float,7>& levels){
        if(peakWarnings_!=levels){peakWarnings_=levels;repaint();}
    }
    void refreshCarveDomain(){
        endCarveGesture();bindCarveRepaints();
        // Never retain a previous bank's composited CARVE pixels.
        responseOverlayValid_=false;responseOverlay_={};responseDb_.fill(0.f);
        repaint();
    }
    void refreshCompressorMeter(){
        auto values=processor_.getBandDynamics(selected_/2);
        for(auto& value:values)value=std::round(value*10.f)*.1f;
        const float applied=std::round(processor_.getBandAppliedCompDb(selected_/2)*10.f)*.1f;
        if(values!=dynamicsReadout_||applied!=appliedCompDb_){dynamicsReadout_=values;appliedCompDb_=applied;repaint();}
    }
    void setPresentation(int mode,int slot) {
        if(mode_!=mode||slot_!=slot){mode_=mode;slot_=slot;mercuryPaintCount_=0;repaint();}
    }
private:
    bool closingVisual_=false,deferVisualPaint_=false,visualPaintPending_=false;
    double lastVisualPaintMs_=-1.;
    std::uint64_t paintedFrames_=0;
    void paintStaticFrame(juce::Graphics&) const;
    void paintSignal(juce::Graphics&);
    void paintRails(juce::Graphics&) const;
    double displayVisible_=1;
    float opticalX_=0.f,opticalY_=0.f;
    juce::Image shutdownFrame_;
    bool shutdownCaptured_=false,screenPowered_=true;
    float shutdownDpi_=1.f;
    double bootProgress_=-1.; // Negative: normal measured-spectrum compositor.
    juce::Image signalFrame_;
    juce::Image staticFrame_;
    float staticFrameScale_=0;
    PRISMVSTAudioProcessor& processor_;
    std::array<float,PRISMVSTAudioProcessor::labBars> bands_{},peaks_{};
    std::array<float,7> peakWarnings_{};
    int selected_=0,dragging_=-1,draggingCarve_=-1,draggingInterior_=-1;
    int dragCarveBand_=-1,dragCarveDomain_=-1;
    unsigned dragCarveRevision_=0;
    std::array<juce::RangedAudioParameter*,2> dragCarveParameters_{};
    void endCarveGesture();
    float dragStartX_=0.0f,dragStartHz_=0.0f;
    double snapTargetHz_=0.0;
    std::array<bool,prism::bands::v2::kNodes> bandGestures_ {};
    scalpel::bands::Model dragStartModel_ {},dragOriginalModel_ {};
    bool fineDragging_=false;
    bool bodyDragGlobal_=false;
    bool releasedMagnetDrag_=false;
    int mode_=0,slot_=0;
    surgery::LiveSpectrumEnvelope<PRISMVSTAudioProcessor::labBars> spectrumEnvelope_;
    int displayDomain_=0;
    bool displayInput_=false;
    unsigned lastSoloGraphMask_=0;
    double routingBlendRemaining_=0.0;
    unsigned displayTraceSoloMask_=0; // trace association; independent of live control visibility
    scalpel::analysis::AnalyzerLayout displayTraceLayout_{};
    bool displayTraceLayoutKnown_=false;
    std::array<float,surgery::kBandTerritories> peakReadouts_ {};
    bool hover_=false,frozen_=false,xrayActive_=false,bloodActive_=false;
    juce::Point<float> mouse_;
    std::array<float,3> dynamicsReadout_{-144.f,0.f,0.f};
    float appliedCompDb_=0.f;
    std::array<float,2049> responseDb_{};
    struct ResponseProbe {float x=0;std::complex<double> z1;};
    std::array<ResponseProbe,2049> responseProbes_;
    std::array<double,3> responseProbeKey_{};
    juce::Image spectralHeat_{juce::Image::ARGB,PRISMVSTAudioProcessor::labBars,224,true,juce::SoftwareImageType{}};
    std::array<float,PRISMVSTAudioProcessor::labBars> heatLevels_{};
    bool heatValid_=false;
    std::array<float,7> paintOptions_{};
    surgery::weather::Interpretation weatherInterpretation_;
    surgery::weather::Field weatherField_;
    juce::Image weatherImage_{juce::Image::RGB,128,64,true,juce::SoftwareImageType{}};
    bool weatherActive_=false;int weatherStyle_=0;float visualPhase_=0;
    // GPU fluid runs on the editor thread and is always downstream of the FFT.
    // The original liquid image remains a reliable CPU renderer fallback.
    juce::Image mercuryMaterial_{juce::Image::ARGB,720,144,true,juce::SoftwareImageType{}};
    scalpel::optics::WrappedRaster wrappedRaster_{720,144};
    scalpel::blood::Field blood_;
    scalpel::sacred::State sacredState_;
    scalpel::sacred::Prepared sacredPrepared_;
    std::array<float,97> sacredPrior_{};
    scalpel::heartbeat::Gate sacredGate_;
    double sacredLastTick_=-1.;
    std::uint64_t sacredRoutingRevision_=0;
    scalpel::optics::TemporalAnatomy temporalAnatomy_;
    std::array<float,PRISMVSTAudioProcessor::labBars> temporalInput_=[] { std::array<float,PRISMVSTAudioProcessor::labBars> frame{};frame.fill(-144.f);return frame; }();
    int opticalMode_=0;
    juce::Image mercury3DImage_;
    scalpel::xray::FluidVolume3D mercury3D_;
    double mercuryElapsed_=1.0/60.0;
    unsigned mercuryPaintCount_=0;
    std::array<float,8> opticalCacheKey_{};
    std::array<float,PRISMVSTAudioProcessor::labBars> cloudContourCache_{},cloudRawCache_{};
    scalpel::visual2::native::PhantomMotion phantomMotion_;
    scalpel::visual2::native::ReactiveMaterial reactiveMaterial_;
    float mercuryPhase_=0;
    scalpel::xray::LiquidSurface<> mercurySurface_;
    juce::Image responseOverlay_;
    std::array<double,7*44> responseOverlayKey_{};

    bool responseOverlayValid_=false;
    // The graph observes the same host parameters as the controls. Carve
    // edits must invalidate it even when FFT frames are silent or frozen.
    static constexpr std::array<const char*,7> carveRepaintFields_{"on","hz","depth","gain_db","q","steepness","filter_type"};
    std::array<std::unique_ptr<juce::ParameterAttachment>,
               7*(surgery::kSlots*carveRepaintFields_.size()+11)> carveRepaintAttachments_;
    void bindCarveRepaints();

    juce::Rectangle<float> area() const;
    float freqToX(float f) const;
    float xToFreq(float x) const;
    float param(int i,const char* suffix) const;
    juce::Point<float> boundaryPoint(int node,const scalpel::bands::Model&) const;
    int hitNode(juce::Point<float>,bool cycleCoincidentBand=false) const;
    int hitBandInterior(juce::Point<float>) const;
    scalpel::bands::Model loadBandModel() const;
    void storeBandModel(const scalpel::bands::Model&);
    void endBandGesture();
    double snappedFrequency(double,bool disableSnap,int movingBand,
                            scalpel::bands::Anchor movingAnchor);
    int hitCarveNode(juce::Point<float>) const;
    int hitCarveTab(juce::Point<float>) const;
    void popup(juce::Component* bandButton=nullptr,juce::Point<int> screenPoint={},int magnetNode=-1);
    // CARVE frequency memory remains independent of magnet motion.
    juce::Colour colour(int territory) const;
};

class BandsEditor final:private scalpel::lifecycle::Tail,public juce::AudioProcessorEditor,private juce::Timer {
public:
    explicit BandsEditor(PRISMVSTAudioProcessor&);
    ~BandsEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void paintOverChildren(juce::Graphics&) override;
    bool presentationSuspendedForDiagnostics() const noexcept {return presentationSuspended_;}
    int presentationTimerForDiagnostics() const noexcept {return getTimerInterval();}
    juce::Point<int> backgroundRasterSize() const noexcept {return {rackBackground_.getWidth(),rackBackground_.getHeight()};}
private:
    using SliderA=juce::AudioProcessorValueTreeState::SliderAttachment;
    bool closing_=false;
    OmnisClackButton graphPower_{"GRAPH POWER"};
    scalpel::omnis::PowerScreenLifecycle powerScreen_;
    scalpel::omnis::SymbioteMotion symbiote_;
    bool screenReady_=false,initialScreenChecked_=false,presentationSuspended_=false;
    bool dismissWheelPending_=false;
    bool hostPresentationVisible() const;
    void suspendPresentation(double now);
    void hostVisibilityChanged();
    void disconnectControls();
    void updatePowerScreen(double now);
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    scalpel::omnis::Shear transition_;
    juce::Image outgoing_,incoming_;
    juce::Component transitionShield_;
    juce::Point<int> lowerRasterSize() const;
    juce::Image makeLowerRaster() const;
    void refreshTransitionRaster();
    juce::Image captureLower();
    void drawTransition(juce::Graphics&,double);
    bool reducedMotion() const;

    void paintRack(juce::Graphics&);
    void layoutRack();
    void setSelectedEnabled(bool carve,bool enabled);
    void updateCarveTightness();
    using ButtonA=juce::AudioProcessorValueTreeState::ButtonAttachment;
    PRISMVSTAudioProcessor& processor_;
    SurgeryLookAndFeel lookAndFeel_;
    BandsGraph graph_;
    juce::Image rackBackground_;
    int backgroundMode_=-1;
    float backgroundScale_=0;
    double lastResizeMs_=0.0;
    bool resizeRasterPending_=false;
    std::array<BandSelectorButton,7> bandTerritoryButtons_;
    std::array<double,7> peakWarningUntilMs_{};
    std::uint64_t lastPeakRevision_=0;
    SurgeryFineWheelSlider gain_,limitAmount_,analyzerSlope_,analyzerMemory_,traceMorph_,displayRange_;
    SurgeryFineWheelSlider threshold_;
    juce::ComboBox analyzerDepth_,weatherMode_,jukeMode_;
    juce::Label jukeModeLabel_;
    juce::TextButton reducedMotion_{"REDUCED MOTION"};
    double weatherTick_=0;
    std::unique_ptr<SurgeryVisualChoiceAttachment> weatherModeA_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> jukeModeA_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> reducedMotionA_;
    OmnisClackButton heatToggle_{"SONAR ON"},freezeButton_{"FREEZE"};
    OmnisClackButton mono_{"MONO"},on_{"ON"},off_{"OFF"},solo_{"SOLO"},
        phase_{"DECAY"},limit_{"LIMIT"};
    int mode_=0,carveSlot_=0;
    std::array<std::array<int,4>,7> carveFocus_{};
    void selectCarveSlot(int slot);
    void showCarveTypeMenu(int slot);
    std::array<OmnisClackButton,3> modeButtons_;
    std::array<OmnisClackButton,3> masterButtons_;
    int boundEditDomain_=-1;
    unsigned boundCarveRevision_=0;
    OmnisClackButton masterLabel_{"MASTER"};
    // Four exclusive monitor views. MASTER and STEREO share the full audio domain.
    enum class MonitorView {master,stereo,mid,side};
    MonitorView monitorView_=MonitorView::master;
    void selectMonitorView(MonitorView view);
    void refreshMonitorButtons();
    std::array<OmnisClackButton,4> carveSlotButtons_;
    SurgeryFineWheelSlider carveFrequency_,carveDepth_;
    SurgeryFineWheelSlider carveQ_;
    OmnisClackButton xrayButton_{"X-RAY"};
    OmnisClackButton vitalButton_{"CLOUD"};
    std::array<OmnisClackButton,4> opticalButtons_;
    std::unique_ptr<ButtonA> xrayAttachment_;
    OmnisClackButton carveOn_{"ON"},carveOff_{"OFF"};
    juce::TextButton carveDynamic_{"DYNAMIC"};
    juce::Label carveFrequencyLabel_,carveDepthLabel_,carveQLabel_;
    std::unique_ptr<SurgeryLogSliderAttachment> carveFrequencyA_,carveQA_;
    std::unique_ptr<ScalpelCarveGainAttachment> carveDepthA_;
    std::unique_ptr<ButtonA> carveOnA_,carveDynamicA_;
    juce::Label title_,selection_,status_,gainLabel_,thresholdLabel_,
        analyzerDepthLabel_,analyzerSlopeLabel_,analyzerMemoryLabel_,analyzerLegend_,traceMorphLabel_,displayRangeLabel_;
    using ComboA=juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<SliderA> gainA_,limitAmountA_,analyzerSlopeA_,analyzerMemoryA_,traceMorphA_,displayRangeA_;
    std::unique_ptr<ExcaliburCompAttachment> thresholdA_;
    std::unique_ptr<ComboA> analyzerDepthA_;
    std::unique_ptr<ButtonA> monoA_,onA_,soloA_,phaseA_,limitA_;
    juce::TextButton bypass_{"BYPASS"},compare_{"A / B: A"},copy_{"COPY A > B"};
    juce::TextButton save_{"SAVE"},load_{"LOAD"};
    OmnisClackButton peakHold_{"PEAK HOLD"};
    juce::Slider output_;
    juce::Label outputLabel_,compLabel_,ratioLabel_,detectorLabel_;
    ScalpelCarouselComboBox compressor_,ratio_;
    juce::ComboBox detector_;
    std::unique_ptr<juce::ParameterAttachment> compressorA_;
    std::unique_ptr<ComboA> ratioA_,detectorA_;
    std::unique_ptr<SliderA> outputA_;
    std::unique_ptr<ButtonA> bypassA_;
    std::unique_ptr<juce::FileChooser> presetChooser_;

    void choosePreset(bool save);
    int node_=0;
    void bindNode(int n);
    void bindCarve();
    void setMode(int mode);
    void updateCarveButtons();
    void updateBandTerritoryButtons();
    void timerCallback() override;
    void refreshEditor(bool explicitControlAction);
    void setOpticalHostValue(const char* id,float value);
    void chooseOpticalCompanion(int slot,bool on=true);
    void showCustomWheel();
    void finishCustomGesture();
    bool customGestureActive_=false;
    std::unique_ptr<juce::Component> customCallout_;
    void closeCustomWheel();
    void mouseDown(const juce::MouseEvent&) override;
};


