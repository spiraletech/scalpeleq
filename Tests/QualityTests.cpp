#include "SurgeryDualKnobUITests.h"
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/ScalpelFluid3D.h"
#include "../Source/ScalpelAssets.h"
#include "../Source/ScalpelReferenceLayout.h"
#include "../Source/ScalpelMaterials.h"
#include "../Source/SurgeryLogSliderAttachment.h"
#include "../Source/SurgeryPrecision.h"
#include <BinaryData.h>
#include <chrono>
#include <fstream>
#include <thread>
#include <vector>
#include <iostream>
#include <cstring>
#include <stdexcept>
#include "SurgeryUI104.h"
#include "SurgeryUI105.h"
#include "SurgeryUI106.h"
#include "SurgeryRecoveryTests.h"
#include "SurgeryChassisTests.h"
#include "SurgeryWeatherUITests.h"
#include "ScalpelFinishTests.h"

void startAllocationProbe() noexcept;
std::size_t finishAllocationProbe() noexcept;

namespace {
void set(PRISMVSTAudioProcessor& p,const juce::String& id,float value){
    auto* parameter=p.apvts.getParameter(id);
    if(parameter==nullptr)throw std::runtime_error("Missing parameter: "+id.toStdString());
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}
void tone(juce::AudioBuffer<float>& b,int offset,double rate=48000.0){
    for(int i=0;i<b.getNumSamples();++i){
        const double t=(offset+i)/rate;
        const float x=(float)(0.12*std::sin(t*900*juce::MathConstants<double>::twoPi)
                            +0.035*std::sin(t*6200*juce::MathConstants<double>::twoPi));
        b.setSample(0,i,x);b.setSample(1,i,x*0.85f);
    }
}
bool click(juce::Component& parent,const juce::String& caption){
    for(auto* child:parent.getChildren()){
        if(auto* b=dynamic_cast<juce::TextButton*>(child);b&&b->getButtonText()==caption){
            if(b->onClick)b->onClick();return true;
        }
    }
    return false;
}
}

// Regression for a host removing Scalpel while the UI and FFT worker have
// both been active. This intentionally exercises the release/prepare cycles
// used by DAWs when changing mixer chains without modifying sound parameters.
bool verifyPluginRemovalLifecycle() {
    // Static PNGs must remain software-backed so no Direct2D/NVIDIA resource
    // survives until Windows loader-lock teardown.
    for(const auto& image:{
        scalpel::materials::carbon(),
        scalpel::loadSoftwareAsset(BinaryData::scalpelknob_png,BinaryData::scalpelknob_pngSize),
        scalpel::loadSoftwareAsset(BinaryData::scalpelfreeze_png,BinaryData::scalpelfreeze_pngSize),
        scalpel::loadSoftwareAsset(BinaryData::scalpelheatmap_png,BinaryData::scalpelheatmap_pngSize),
        scalpel::loadSoftwareAsset(BinaryData::approvedreference_png,BinaryData::approvedreference_pngSize)}) {
        if(!image.isValid() ||
           image.getPixelData()->createType()->getTypeID()!=juce::SoftwareImageType{}.getTypeID()) {
            std::cerr<<"UNLOAD: artwork is not software-backed\\n";
            return false;
        }
    }
    constexpr int cycles=12;
    for(int cycle=0;cycle<cycles;++cycle){
        auto processor=std::make_unique<PRISMVSTAudioProcessor>();
        static constexpr std::array<int,7> expectedBandColours{
            0xE05246,0xD99045,0x6EAA78,0x55BFCB,0x425D9B,0x9A63B8,0xD97A9C
        };
        for(int band=0;band<7;++band){
            const auto id="surgery_root"+juce::String(band+1)+"_rgb";
            const auto* colour=processor->apvts.getRawParameterValue(id);
            if(colour==nullptr||juce::roundToInt(colour->load())!=expectedBandColours[(size_t)band]){
                std::cerr<<"UI: incorrect default colour for BAND "<<band+1<<"\\n";
                return false;
            }
        }
        if(auto* phase=processor->apvts.getParameter(
               PRISMVSTAudioProcessor::bandTerritoryControlId(0,"phase"));
           phase==nullptr||phase->getName(64)!="BAND 1 PHASE CORRECTION"){
            std::cerr<<"UI: PHASE parameter contract is not PHASE CORRECTION\\n";
            return false;
        }
        processor->prepareToPlay(48000.0,256);
        // Exercise all independent VITAL/X-RAY combinations on host unload.
        // VITAL now owns the CPU material previously controlled by X-RAY.
        set(*processor,"scalpel_xray",cycle%2==0?1.0f:0.0f);
        set(*processor,"black_blood_enabled",(cycle/2)%2==0?1.0f:0.0f);
        if(processor->getLatencySamples()!=0){
            std::cerr<<"UNLOAD: unexpected reported plugin latency\\n";
            return false;
        }
        {
            std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
            if(!editor){std::cerr<<"UNLOAD: editor construction failed\\n";return false;}
            bool bandModeSelected=false;
            for(auto* child:editor->getChildren()){
                if(dynamic_cast<juce::ResizableCornerComponent*>(child)!=nullptr){
                    std::cerr<<"UI: generic bottom-right resize grip is visible\\n";
                    return false;
                }
                if(auto* button=dynamic_cast<juce::TextButton*>(child);
                   button&&button->getButtonText()=="BAND MODE")
                    bandModeSelected=button->getToggleState();
            }
            if(!bandModeSelected){
                std::cerr<<"UI: fresh editor did not start on BAND MODE\\n";
                return false;
            }
            juce::AudioBuffer<float> block(2,256);
            juce::MidiBuffer midi;
            for(int frame=0;frame<32;++frame){
                tone(block,frame*256);
                processor->processBlock(block,midi);
            }
            juce::Timer::callPendingTimersSynchronously();
            if(cycle%3==0 || cycle%2==0){
                const auto image=editor->createComponentSnapshot(editor->getLocalBounds());
                if(!image.isValid()){std::cerr<<"UNLOAD: invalid editor snapshot\\n";return false;}
            }
            // The editor is removed while the analyzer worker still exists.
            editor.reset();
        }
        processor->releaseResources();
        if(cycle%2==0){
            processor->prepareToPlay(48000.0,256);
            juce::AudioBuffer<float> block(2,256);
            juce::MidiBuffer midi;
            tone(block,cycle*256);
            processor->processBlock(block,midi);
            processor->releaseResources();
        }
        // Processor destruction must join the analyzer and unregister async
        // parameter listeners without leaving a callback into dead memory.
        processor.reset();
    }
    std::cerr<<"UNLOAD: "<<cycles<<" open/play/remove/restart cycles passed\\n";
    return true;
}

bool verifyMagneticGraphGesture(){
    auto processor=std::make_unique<PRISMVSTAudioProcessor>();
    processor->setCarveEditDomain(0);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    if(!editor)return false;
    BandsGraph* graph=nullptr;
    for(auto* child:editor->getChildren())
        if(auto* candidate=dynamic_cast<BandsGraph*>(child))graph=candidate;
    if(!graph)return false;

    const auto plot=scalpel::reference::plotLocal();
    const auto x=[&](double hz){
        return plot.getX()+plot.getWidth()*(float)prism::bands::visual::graphUnit(hz);
    };
    const auto hz=[&](int node){
        return processor->apvts.getRawParameterValue(
            PRISMVSTAudioProcessor::bandNodeId(node,"hz"))->load();
    };
    const auto start=juce::Point<float>{x(std::sqrt((double)hz(4)*hz(5))),
        plot.getY()+plot.getHeight()*.25f};
    const auto originalRatio=hz(5)/hz(4);
    const auto time=juce::Time::getCurrentTime();
    const auto event=[&](juce::Point<float> point,int buttons,bool dragged){
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
            point,juce::ModifierKeys(buttons),1.f,0,0,0,0,graph,graph,
            time,start,time,1,dragged);
    };
    const auto held=juce::ModifierKeys::leftButtonModifier;
    const auto factory=processor->magneticBandModel();
    const auto unchangedExcept=[&](const scalpel::bands::Model& before,int selected){
        const auto after=processor->magneticBandModel();
        if(!after.valid())return false;
        for(int i=0;i<7;++i)if(i!=selected)
            if(after.bands[i].left!=before.bands[i].left||after.bands[i].right!=before.bands[i].right)return false;
        return true;
    };
    // Fully packed factory rail: no independent translation is legal.
    graph->mouseDown(event(start,held,false));
    graph->mouseDrag(event(start.translated(12.f,0.f),held,true));
    graph->mouseUp(event(start.translated(12.f,0.f),0,true));
    if(!unchangedExcept(factory,-1))return false;
    // Open genuine space without borrowing another territory.
    auto spaced=factory;spaced.remove(1);spaced.remove(3);
    processor->setMagneticBandModel(spaced);
    graph->mouseDown(event(start,held,false));
    graph->mouseDrag(event(start.translated(12.f,0.f),held,true));
    if(hz(4)<=120.f||hz(5)<=250.f||!unchangedExcept(spaced,2)
        ||std::abs(hz(5)/hz(4)-originalRatio)>.001f)return false;
    graph->mouseDrag(event(start.translated(300.f,0.f),held,true));
    graph->mouseUp(event(start.translated(300.f,0.f),0,true));
    if(hz(5)>500.f||!unchangedExcept(spaced,2)
        ||std::abs(hz(5)/hz(4)-originalRatio)>.001f)return false;
    // CTRL translates the entire layout only where the outer rails allow it.
    auto global=factory;global.bands[0].left=30.;global.bands[6].right=15000.;
    processor->setMagneticBandModel(global);
    const int ctrl=held|juce::ModifierKeys::ctrlModifier;
    graph->mouseDown(event(start,ctrl,false));
    graph->mouseDrag(event(start.translated(12.f,0.f),ctrl,true));
    graph->mouseUp(event(start.translated(12.f,0.f),0,true));
    const auto moved=processor->magneticBandModel();
    const double factor=moved.bands[0].left/global.bands[0].left;
    if(!moved.valid()||factor<=1.)return false;
    for(int i=0;i<7;++i){
        if(std::abs(moved.bands[i].left-global.bands[i].left*factor)>global.bands[i].left*.0003+.02||
           std::abs(moved.bands[i].right-global.bands[i].right*factor)>global.bands[i].right*.0003+.02)return false;
    }
    processor->setMagneticBandModel(factory);

    const auto presence=PRISMVSTAudioProcessor::bandTerritoryControlId(2,"present");
    const auto enabled=PRISMVSTAudioProcessor::bandTerritoryControlId(2,"on");
    const float originalEnabled=processor->apvts.getRawParameterValue(enabled)->load();
    auto removed=processor->magneticBandModel();
    removed.remove(2);processor->setMagneticBandModel(removed);
    const float removedLow=hz(4);
    const auto removedCenter=juce::Point<float>{x(std::sqrt((double)hz(4)*hz(5))),start.y};
    graph->mouseDown(event(removedCenter,held,false));
    graph->mouseDrag(event(removedCenter.translated(-25.f,0.f),held,true));
    graph->mouseUp(event(removedCenter.translated(-25.f,0.f),0,true));
    if(hz(4)!=removedLow)return false;
    graph->mouseDoubleClick(event(removedCenter,held,false));
    if(processor->apvts.getRawParameterValue(presence)->load()!=1.f
        ||processor->apvts.getRawParameterValue(enabled)->load()!=originalEnabled)return false;

    // Second double click creates a neutral CARVE, never moves a magnet.
    const auto restored=processor->magneticBandModel();
    graph->mouseDoubleClick(event(removedCenter,held,false));
    if(!unchangedExcept(restored,-1))return false;
    const auto id=processor->domainCarveId(2,0,0,"on");
    if(processor->apvts.getRawParameterValue(id)->load()!=1.f||
       processor->getEditCarveGainDb(2,0)!=0.f)return false;
    if(!click(*editor,"ANALYZE"))return false;
    for(auto* child:editor->getChildren())
        if(auto* slider=dynamic_cast<juce::Slider*>(child);slider&&slider->isVisible()&&slider->getComponentID()!="master-output-trim"
            &&slider->getMaximum()==10.0){
            slider->setValue(0.0,juce::sendNotificationSync);
            if(slider->getTextFromValue(slider->getValue())!="-0.18"
                ||processor->apvts.getRawParameterValue("aura_memory")->load()!=0.f)return false;
            slider->setValue(.18,juce::sendNotificationSync);
            return slider->getTextFromValue(slider->getValue())=="0.00"
                &&std::abs(processor->apvts.getRawParameterValue("aura_memory")->load()-.18f)<.0001f
                &&std::abs(slider->getValueFromText("0.00")-.18)<.0001;
        }
    return false;
}
bool verifyCarveGraphSync(){
    auto p=std::make_unique<PRISMVSTAudioProcessor>();
    p->setCarveEditDomain(0);
    p->prepareToPlay(48000,512);
    set(*p,"scalpel_xray",0);set(*p,"aura_color",0);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    BandsGraph* graph=nullptr;
    for(auto* child:editor->getChildren())if(auto* g=dynamic_cast<BandsGraph*>(child))graph=g;
    if(!graph||!click(*editor,"CARVE"))return false;
    // Freeze only the FFT. Parameter controls must still redraw. Do not
    // feed audio or move the mouse, which previously hid the stale-marker bug.
    graph->setFrozen(true);
    editor->setVisible(false);editor->addToDesktop(0);editor->setTopLeftPosition(25,25);editor->setVisible(true);
    // Park the native cursor over the header once. An inherited desktop
    // cursor over the lens can open a hover readout that hides test pixels.
    juce::Desktop::getInstance().getMainMouseSource().setScreenPosition(
        editor->localPointToGlobal(juce::Point<int>{100,40}).toFloat());
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    const auto save=[](const juce::Image& image,const juce::String& name){
        juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile(name));
        out.setPosition(0);out.truncate();return juce::PNGImageFormat().writeImageToStream(image,out);
    };
    std::ofstream measurements("surgery-carve-graph-sync.csv");
    measurements<<"root,slot,hz,expected_x,painted_x\n";
    // GENESIS: the first native paint must contain the branded boot frame,
    // then both directions of the real power button must visibly animate.
    // Do not start the original frozen-CARVE test while the boot compositor
    // intentionally owns its viewport.
    const auto waitFor=[&](auto condition){
        const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(4);
        while(!condition()){
            if(std::chrono::steady_clock::now()>=end)return false;
            pump(10);
        }
        return true;
    };
    const auto fail=[](const char* why){
        std::cerr<<"GENESIS NATIVE: "<<why<<'\n';return false;
    };
    const auto plotPixels=scalpel::reference::plotLocal().toNearestInt().reduced(4);
    const auto litPixels=[&](const juce::Image& image,int minimum){
        int count=0;
        if(!image.isValid())return -1;
        const auto roi=plotPixels.getIntersection(image.getBounds());
        for(int y=roi.getY();y<roi.getBottom();++y)
            for(int x=roi.getX();x<roi.getRight();++x){
                const auto colour=image.getPixelAt(x,y);
                if(std::max({colour.getRed(),colour.getGreen(),colour.getBlue()})>minimum)++count;
            }
        return count;
    };
    const auto snapshot=[&]{return graph->createComponentSnapshot(graph->getLocalBounds());};
    if(p->apvts.getRawParameterValue("sonar_reduced_motion")->load()<.5f)
        return fail("factory reduced-motion default was not exercised");
    if(!waitFor([&]{const auto progress=graph->bootProgressForDiagnostics();return progress>=.40&&progress<=.78;}))
        return fail("branded startup did not appear");
    const auto brand=snapshot();
    if(litPixels(brand,70)<100||!save(brand,"surgery-ui-GENESIS-boot.png"))
        return fail("startup logo not rendered into graph pixels");
    const auto online=[&]{return graph->bootProgressForDiagnostics()<0.&&graph->screenVisibilityForDiagnostics()==1.;};
    if(!waitFor(online))return fail("startup never reached online");
    const auto beforePower=snapshot();
    if(litPixels(beforePower,15)<100||!save(beforePower,"surgery-ui-GENESIS-online.png"))
        return fail("online analyzer not rendered");
    juce::TextButton* power=nullptr;
    for(auto* child:editor->getChildren())
        if(auto* button=dynamic_cast<juce::TextButton*>(child);button&&button->getButtonText()=="GRAPH POWER")power=button;
    if(!power||!power->isShowing()||!power->getToggleState())
        return fail("native power control unavailable");
    const auto moving=[&]{const auto v=graph->screenVisibilityForDiagnostics();return v>.10&&v<.90;};
    power->triggerClick();
    if(!waitFor([&]{return p->apvts.getRawParameterValue("surgery_bypass")->load()>=.5f&&moving();}))
        return fail("power off did not produce an intermediate frame");
    const auto shutdown=snapshot();
    if(litPixels(shutdown,10)<=0||!save(shutdown,"surgery-ui-GENESIS-shutdown.png"))
        return fail("shutdown frame not rendered");
    if(!waitFor([&]{return graph->screenVisibilityForDiagnostics()==0.;}))
        return fail("power off never settled");
    const auto off=snapshot();
    if(litPixels(off,16)<100||litPixels(off,180)>100||!save(off,"surgery-ui-GENESIS-off.png"))
        return fail("standby glass missing or excessively bright");
    power->triggerClick();
    if(!waitFor([&]{const auto t=graph->bootProgressForDiagnostics();return t>=.44&&t<=.76;}))
        return fail("power on did not replay logo");
    const auto replay=snapshot();
    if(litPixels(replay,180)<100||!save(replay,"surgery-ui-GENESIS-replay.png"))
        return fail("missing bright wordmark during replay");
    if(!waitFor([&]{return p->apvts.getRawParameterValue("surgery_bypass")->load()<.5f&&moving();}))
        return fail("power on did not produce an intermediate frame");
    const auto wake=snapshot();
    if(litPixels(wake,10)<=0||!save(wake,"surgery-ui-GENESIS-wake.png"))
        return fail("wake frame not rendered");
    if(!waitFor(online)||!power->getToggleState())
        return fail("power on never reached online");
    if(p->apvts.getRawParameterValue("sonar_reduced_motion")->load()<.5f)
        return fail("power cycle changed the analyzer preference");
    std::cout<<"GENESIS NATIVE: branded boot, intermediate shutdown/wake, reflective CRT standby and replay, online and bypass synchronization PASS\n";
    // Original redraw/marker checks remain unchanged.
    pump(100);
    for(int bandOrdinal:{0,3,6}){
        if(!click(*editor,"BAND "+juce::String(bandOrdinal+1)))return false;
        const auto bounds=surgery::precision::bandTerritoryBounds(
            p->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandNodeId(bandOrdinal*2,"hz"))->load(),
            p->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandNodeId(bandOrdinal*2+1,"hz"))->load());
        for(int slot=0;slot<4;++slot){
            if(!click(*editor,"C"+juce::String(slot+1)))return false;
            for(int other=0;other<4;++other)set(*p,PRISMVSTAudioProcessor::carveId(bandOrdinal,other,"on"),other==slot?1.f:0.f);
            std::vector<juce::Slider*> sliders;
            for(auto* child:editor->getChildren())if(auto* s=dynamic_cast<juce::Slider*>(child);s&&s->isVisible()&&s->getComponentID()!="master-output-trim")sliders.push_back(s);
            std::sort(sliders.begin(),sliders.end(),[](auto* a,auto* b){return a->getX()<b->getX();});
            if(sliders.size()!=3)return false;
            auto* frequency=sliders[0];
            frequency->setValue(bounds.lo,juce::sendNotificationSync);pump(60);
            for(double position:{.1,.5,.9}){
                const auto before=graph->paintedFrames();
                frequency->setValue(bounds.lo*std::pow(bounds.hi/bounds.lo,position),juce::sendNotificationSync);
                pump(60);
                // Check native redraw BEFORE taking a snapshot. Snapshots
                // force paint and cannot by themselves detect invalidation bugs.
                if(graph->paintedFrames()<=before){std::cerr<<"CARVE graph did not repaint on frequency edit\n";return false;}
                const auto actual=p->apvts.getRawParameterValue(PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"hz"))->load();
                if(std::abs(actual-frequency->getValue())>.02)return false;
                const auto plot=scalpel::reference::plotLocal();
                const double expectedX=plot.getX()+plot.getWidth()*std::log(actual/20.)/std::log(1000.);
                const int y=juce::roundToInt(plot.getCentreY());
                const auto image=graph->createComponentSnapshot(graph->getLocalBounds());
                double sumX=0;int count=0;
                for(int py=y-4;py<=y+4;++py)for(int x=juce::roundToInt(expectedX)-9;x<=juce::roundToInt(expectedX)+9;++x){
                    const auto c=image.getPixelAt(x,py);
                    if(c.getRed()>245&&c.getGreen()>245&&c.getBlue()>245){sumX+=x+.5;++count;}
                }
                if(count<12||std::abs(sumX/count-expectedX)>2.){
                    save(editor->createComponentSnapshot(editor->getLocalBounds()),"surgery-ui-CARVE-frequency-failure.png");
                    std::cerr<<"CARVE marker does not match Hz: "<<actual<<" expected x "<<expectedX<<" white pixels "<<count<<"\n";return false;
                }
                measurements<<bandOrdinal<<','<<slot<<','<<actual<<','<<expectedX<<','<<sumX/count<<'\n';
                if(bandOrdinal==0&&slot==0&&!save(editor->createComponentSnapshot(editor->getLocalBounds()),
                    "surgery-ui-CARVE-frequency-"+juce::String(juce::roundToInt(position*100))+".png"))return false;
            }
            // Host-side changes arrive asynchronously on the message thread,
            // without a slider gesture, fresh FFT frame, or mouse movement.
            const auto before=graph->paintedFrames();
            const float hz=std::sqrt(bounds.lo*bounds.hi);
            std::thread automation([&]{set(*p,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"hz"),hz);});automation.join();
            pump(80);
            if(graph->paintedFrames()<=before||std::abs(frequency->getValue()-hz)>.02)return false;
            for(const auto& change:std::array<std::pair<const char*,float>,3>{{{"depth",12.f},{"q",24.f},{"on",0.f}}}){
                const auto paints=graph->paintedFrames();
                set(*p,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,change.first),change.second);pump(60);
                if(graph->paintedFrames()<=paints)return false;
            }
        }
    }
    editor->setVisible(false);editor->removeFromDesktop();
    std::cout<<"CARVE graph: native redraws during frozen silence; Hz marker alignment; 3 bands x 4 slots; host automation, depth/Q/ON updates passed\n";
    return true;
}

// Real UI attachment -> host parameter -> native audio. Offline mode
// makes this deterministic; the live worker has its own R11 gate.
static bool verifyDecayHostPath(){
    using P=PRISMVSTAudioProcessor;
    constexpr int band=4,rate=48000,block=480;
    auto fail=[](const char* reason){std::cerr<<"DECAY HOST FAIL: "<<reason<<'\n';return false;};
    auto make=[](){auto p=std::make_unique<P>();p->setNonRealtime(true);p->prepareToPlay(rate,block);return p;};
    auto dry=make(),wet=make();
    auto ui=std::unique_ptr<juce::AudioProcessorEditor>(wet->createEditor());
    BandsGraph* graph=nullptr;juce::Button* control=nullptr;
    for(auto* c:ui->getChildren()){
        if(auto* g=dynamic_cast<BandsGraph*>(c))graph=g;
        if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getButtonText()=="DECAY")control=b;
    }
    if(!graph||!control)return fail("control");
    graph->selectNode(2*band);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
    const auto id=P::bandTerritoryControlId(band,"decay"),trackId=P::bandTerritoryControlId(band,"track");
    const auto phaseId=P::bandTerritoryControlId(band,"phase");
    if(!control->isEnabled()||control->getToggleState())return fail("factory state");
    control->triggerClick();juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
    if(!control->getToggleState()||wet->apvts.getRawParameterValue(id)->load()!=1.f||
       wet->apvts.getRawParameterValue(phaseId)->load()!=0.f||
       wet->apvts.getRawParameterValue(trackId)->load()!=0.f)return fail("independent native gesture");
    for(int i=0;i<7;++i)if(i!=band&&wet->apvts.getRawParameterValue(P::bandTerritoryControlId(i,"decay"))->load()!=0.f)
        return fail("neighbor request");
    juce::MemoryBlock state;wet->getStateInformation(state);
    auto recalled=std::make_unique<P>();recalled->setStateInformation(state.getData(),(int)state.getSize());
    if(recalled->apvts.getRawParameterValue(id)->load()!=1.f)return fail("state recall");
    auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(),(int)state.getSize());
    if(!xml)return fail("state xml");
    for(int i=0;i<7;++i)if(auto* c=xml->getChildByAttribute("id",P::bandTerritoryControlId(i,"decay")))xml->removeChildElement(c,true);
    if(auto* old=xml->getChildByAttribute("id",trackId))old->setAttribute("value",1.);
    juce::MemoryBlock legacy;juce::AudioProcessor::copyXmlToBinary(*xml,legacy);
    recalled->setStateInformation(legacy.getData(),(int)legacy.getSize());
    if(recalled->apvts.getRawParameterValue(id)->load()!=0.f||
       recalled->apvts.getRawParameterValue(trackId)->load()!=1.f)return fail("old TRACK does not arm DECAY");
    ui.reset();
    // Falling envelope stimulus. Match the R03 acceptance behavior, not
    // the superseded TRACK harmonic-target contract.
    juce::AudioBuffer<float> a(2,block),b(2,block);juce::MidiBuffer midi;
    double drySteady=0,wetSteady=0,dryTail=0,wetTail=0;
    for(int n=0;n<130;++n){
        for(int i=0;i<block;++i){
            const double t=double(n*block+i)/rate;
            const float v=float(.25*std::sin(juce::MathConstants<double>::twoPi*1000.*t)*std::exp(-std::max(0.,t-.7)/.15));
            for(int c=0;c<2;++c){a.setSample(c,i,v);b.setSample(c,i,v);}
        }
        dry->processBlock(a,midi);wet->processBlock(b,midi);
        for(int i=0;i<block;++i){
            const double t=double(n*block+i)/rate,d=a.getSample(0,i),w=b.getSample(0,i);
            if(!std::isfinite(w))return fail("nonfinite audio");
            if(t>=.5&&t<.7){drySteady+=d*d;wetSteady+=w*w;}
            if(t>=.8&&t<.95){dryTail+=d*d;wetTail+=w*w;}
        }
    }
    const double steady=10*std::log10(wetSteady/drySteady),tail=10*std::log10(wetTail/dryTail);
    std::cout<<"DECAY HOST steady_db="<<steady<<" tail_db="<<tail<<'\n';
    return std::isfinite(steady)&&std::isfinite(tail)&&std::abs(steady)<.15&&tail< -1.&&tail> -8.||fail("temporal response");
}

bool runQualityTests(){
    if(!scalpel::xray::FluidVolume3D::validateShaderSource()){
        std::cerr<<"X-RAY: GPU shader compilation failed\\n";
        return false;
    }
    juce::ScopedJuceInitialiser_GUI gui;
    if(!verifyMagneticGraphGesture()){
        std::cerr<<"Magnetic graph drag or visual decay regression\n";
        return false;
    }
    if(!verifyDualKnobCalibration())return false;
    if(!verifyScalpelFinish()){std::cerr<<"AAA finish validation failed\n";return false;}
    if(!verifyDecayHostPath())return false;
    {
        auto p=std::make_unique<PRISMVSTAudioProcessor>();p->prepareToPlay(48000,512);
        const int band=4;const auto before=p->getMasterDomain();
        for(int domain=0;domain<3;++domain){
            p->setCarveEditDomain(domain);
            if(p->getMasterDomain()!=before||p->addNeutralCarve(band,domain,800.+100.*domain)!=0)return false;
            set(*p,p->domainCarveId(band,0,domain,"gain_db"),-3.f*(domain+1));
            set(*p,p->domainCarveId(band,0,domain,"steepness"),float(domain+1));
        }
        for(int domain=0;domain<3;++domain){
            p->setCarveEditDomain(domain);
            if(p->getEditCarveGainDb(band,0)!=-3.f*(domain+1)||p->freeCarveSlot(band,domain)!=1)return false;
        }
        auto layout=p->magneticBandModel();
        if(!layout.releaseMagnet(band,scalpel::bands::Anchor::left)||
           !layout.moveAnchor(band,scalpel::bands::Anchor::left,1100.))return false;
        p->setMagneticBandModel(layout);
        juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
        for(int n=0;n<32;++n){tone(audio,n*512);p->processBlock(audio,midi);}
        for(int domain=0;domain<3;++domain)
            if(std::abs(p->apvts.getRawParameterValue(p->domainCarveId(band,0,domain,"hz"))->load()-(800.+100.*domain))>.02)return false;
        juce::MemoryBlock state;p->getStateInformation(state);
        auto copy=std::make_unique<PRISMVSTAudioProcessor>();copy->setStateInformation(state.getData(),(int)state.getSize());
        for(int domain=0;domain<3;++domain){
            copy->setCarveEditDomain(domain);
            if(copy->getEditCarveGainDb(band,0)!=-3.f*(domain+1)||
               copy->apvts.getRawParameterValue(copy->domainCarveId(band,0,domain,"steepness"))->load()!=float(domain+1))return false;
        }
        std::cout<<"EXCALIBUR OMNIS: independent edit domains, occupancy, parked Hz and steepness state recall passed\n";
    }
    {
        PRISMVSTAudioProcessor p;
        auto* parameter=p.apvts.getParameter(PRISMVSTAudioProcessor::carveId(0,0,"hz"));
        // Binding a saved out-of-band value must not rewrite project audio.
        parameter->setValueNotifyingHost(parameter->convertTo0to1(1000.f));
        juce::Slider slider;
        SurgeryLogSliderAttachment attached(*parameter,slider,20,60,.01);
        if(std::abs(parameter->convertFrom0to1(parameter->getValue())-1000.f)>.1f)return false;
        double previous=19;
        for(int i=0;i<=100;++i){
            const double hz=slider.proportionOfLengthToValue(i/100.0);
            if(hz<=previous||hz<19.999||hz>60.001)return false;
            previous=hz;
        }
        if(std::abs(slider.proportionOfLengthToValue(.5)-std::sqrt(1200.0))>.01)return false;
        slider.setValue(40,juce::sendNotificationSync);
        if(std::abs(parameter->convertFrom0to1(parameter->getValue())-40.f)>.02f)return false;
        attached.setBounds(60,120);
        if(std::abs(parameter->convertFrom0to1(parameter->getValue())-40.f)>.02f)return false;
        attached.setBounds(60,60);
        if(slider.isEnabled())return false;
        attached.setBounds(20,60);
        if(!slider.isEnabled()||std::abs(slider.getValue()-40)>.02)return false;
        // Original global automation mapping remains intact.
        if(parameter->getNormalisableRange().start!=20||parameter->getNormalisableRange().end!=20000)return false;
        auto* q=p.apvts.getParameter(PRISMVSTAudioProcessor::carveId(0,0,"q"));
        juce::Slider qSlider;
        SurgeryLogSliderAttachment qAttached(*q,qSlider,.3,96,.001);
        for(int i=0;i<=100;++i){
            const auto value=qSlider.proportionOfLengthToValue(i/100.0);
            if(std::abs(surgery::precision::tightnessPercent((float)value)-i)>.001)return false;
        }
        qSlider.setValue(96,juce::sendNotificationSync);
        if(q->convertFrom0to1(q->getValue())<95.999f)return false;
        qSlider.setValue(.3,juce::sendNotificationSync);
        if(surgery::precision::tightnessPercent(q->convertFrom0to1(q->getValue()))!=0)return false;
        std::cout<<"CARVE: band-local continuous Hz/Q travel, 0% default, and recall-safe attachments passed\n";
    }
    if(!verifyCarveGraphSync()){std::cerr<<"QUALITY: CARVE graph sync failed\n";return false;}
    if(!verifySonarRecovery()){std::cerr<<"QUALITY: sonar recovery failed\n";return false;}
    if(!verifyChassis105()){std::cerr<<"QUALITY: chassis validation failed\n";return false;}
    if(!verifyWeatherUI()){std::cerr<<"QUALITY: weather UI validation failed\n";return false;}
    if(!verifyPluginRemovalLifecycle())return false;
    juce::MidiBuffer midi;
    {
        auto fresh=std::make_unique<PRISMVSTAudioProcessor>();
        fresh->prepareToPlay(48000,512);
        // A stopped DAW transport has no measured peaks: UI must never start red.
        if(fresh->getBandPeakRevision()!=0)return false;
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)
            if(fresh->getBandPeakDb(bandOrdinal)>-120.f)return false;
        {
            std::unique_ptr<juce::AudioProcessorEditor> factory(fresh->createEditor());
            auto image=factory->createComponentSnapshot(factory->getLocalBounds());
            juce::FileOutputStream file(juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-factory-ROOT.png"));
            file.setPosition(0);file.truncate();
            if(!juce::PNGImageFormat().writeImageToStream(image,file))return false;
        }
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
            auto comp=PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"comp");
            auto threshold=PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"threshold");
            if(fresh->apvts.getRawParameterValue(comp)->load()!=0
               ||fresh->apvts.getRawParameterValue(threshold)->load()!=0)return false;
            set(*fresh,threshold,-29.9f);
            if(fresh->apvts.getRawParameterValue(comp)->load()!=0)return false;
        }
        fresh->setCarveEditDomain(0);
        std::unique_ptr<juce::AudioProcessorEditor> ui(fresh->createEditor());
        // Exercise the BAND MODE threshold
        // only after opening the panel that owns that control.
        if(!click(*ui,"BAND MODE")){
            std::cerr<<"QUALITY: BAND MODE control unavailable\n";
            return false;
        }
        bool thresholdFound=false;
        for(auto* child:ui->getChildren())if(auto* label=dynamic_cast<juce::Label*>(child)){
            if(label->getText()=="COMP CONTROL"){
                for(auto* candidate:ui->getChildren())if(auto* slider=dynamic_cast<juce::Slider*>(candidate)){
                    if(std::abs(slider->getBounds().getCentreX()-label->getBounds().getCentreX())<25&&slider->isVisible()){
                        thresholdFound=true;
                        if(slider->onDragStart)slider->onDragStart();
                        slider->setValue(-42,juce::sendNotificationSync);
                        if(slider->getDoubleClickReturnValue()!=0)return false;
                    }
                }
            }
            if(label->getText()=="TRIGGER dBFS")return false;
        }
        if(!thresholdFound||fresh->apvts.getRawParameterValue(
            PRISMVSTAudioProcessor::bandTerritoryControlId(0,"comp"))->load()!=0)return false;
        // Hardware-contract regression: two BAND dials only, no old Surgery
        // utility shelf, no CARVE Dynamic switch. Each processing switch must
        // update the actual host/DSP parameter, not merely illuminate.
        int visibleBandDials=0;
        for(auto* child:ui->getChildren()){
            if(dynamic_cast<juce::Slider*>(child)&&child->isVisible()&&child->getComponentID()!="master-output-trim")++visibleBandDials;
            if(child->isVisible())if(auto* b=dynamic_cast<juce::TextButton*>(child)){
                const auto name=b->getButtonText();
                if(name=="BYPASS"||name=="SAVE"||name=="LOAD"||name.startsWith("COPY "))return false;
            }
        }
        if(visibleBandDials!=2){std::cerr<<"Scalpel Band panel has "<<visibleBandDials<<" visible knobs, expected 2\n";return false;}
        // Exercise both enable commands after every band/slot rebind. This
        // catches commands being overwritten by a second toggle attachment.
        const auto clickVisible=[&](const juce::String& caption){
            for(auto* child:ui->getChildren())
                if(auto* button=dynamic_cast<juce::TextButton*>(child);
                   button&&button->isVisible()&&button->getButtonText()==caption){
                    if(button->onClick)button->onClick();
                    // No timer/message pumping before checking the paired
                    // indicators: command and visual state must agree now.
                    for(auto* peer:ui->getChildren())
                        if(auto* state=dynamic_cast<juce::TextButton*>(peer);
                           state&&state->isVisible()&&(state->getButtonText()=="ON"||state->getButtonText()=="OFF")){
                            const bool selected=state->getButtonText()==caption;
                            if(state->getToggleState()!=selected)return false;
                        }
                    return true;
                }
            return false;
        };
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
            if(!click(*ui,"BAND "+juce::String(bandOrdinal+1))||!click(*ui,"BAND MODE"))return false;
            for(const auto* state:{"OFF","ON","ON","OFF","ON"}){
                if(!clickVisible(state))return false;
                const bool expected=juce::String(state)=="ON";
                if((fresh->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"on"))->load()>=.5f)!=expected)return false;
            }
            const auto muteId=PRISMVSTAudioProcessor::bandMuteId(bandOrdinal);
            if(muteId!="band"+juce::String(bandOrdinal+1)+"_mute"||!fresh->apvts.getParameter(muteId)
               ||fresh->apvts.getParameter(PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"mute")))return false;
            const auto onId=PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"on");
            BandsGraph* bandGraph=nullptr;
            for(auto* c:ui->getChildren()){
                if(auto* b=dynamic_cast<juce::TextButton*>(c);b&&b->isVisible()&&b->getButtonText()=="MUTE")return false;
                if(auto* g=dynamic_cast<BandsGraph*>(c))bandGraph=g;
            }
            if(!bandGraph||fresh->apvts.getRawParameterValue(muteId)->load()>=.5f)return false;
            if(!bandGraph->toggleBandMuteFromMenu(bandOrdinal))return false;
            if(fresh->apvts.getRawParameterValue(muteId)->load()<.5f||fresh->apvts.getRawParameterValue(onId)->load()<.5f)return false;
            if(!clickVisible("OFF")||fresh->apvts.getRawParameterValue(muteId)->load()<.5f)return false;
            if(!bandGraph->toggleBandMuteFromMenu(bandOrdinal))return false;
            if(fresh->apvts.getRawParameterValue(muteId)->load()>=.5f||fresh->apvts.getRawParameterValue(onId)->load()>=.5f)return false;
            if(!clickVisible("ON"))return false;
            if(!click(*ui,"CARVE"))return false;
            for(int slot=0;slot<4;++slot){
                if(!click(*ui,"C"+juce::String(slot+1)))return false;
                std::vector<juce::Slider*> dials;
                juce::Label* tightness=nullptr;
                for(auto* child:ui->getChildren()){
                    if(auto* s=dynamic_cast<juce::Slider*>(child);s&&s->isVisible()&&s->getComponentID()!="master-output-trim")dials.push_back(s);
                    if(auto* label=dynamic_cast<juce::Label*>(child);label&&label->isVisible()&&label->getText()=="Q WIDTH")tightness=label;
                }
                std::sort(dials.begin(),dials.end(),[](auto* a,auto* b){return a->getX()<b->getX();});
                if(dials.size()!=3||!tightness||(tightness->getText()!="Q WIDTH"||dials[2]->getTextFromValue(dials[2]->getValue())!="0.0"))return false;
                // Verify the actual editor callback, without a timer tick.
                dials[2]->setValue(96,juce::sendNotificationSync);
                if((tightness->getText()!="Q WIDTH"||dials[2]->getTextFromValue(dials[2]->getValue())!="100.0"))return false;
                dials[2]->setValue(.3,juce::sendNotificationSync);
                if((tightness->getText()!="Q WIDTH"||dials[2]->getTextFromValue(dials[2]->getValue())!="0.0"))return false;
                if(bandOrdinal==0&&slot==0){
                    auto image=ui->createComponentSnapshot(ui->getLocalBounds());
                    juce::FileOutputStream file(juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-CARVE-Q-zero.png"));
                    file.setPosition(0);file.truncate();
                    if(!juce::PNGImageFormat().writeImageToStream(image,file))return false;
                }
                for(const auto* state:{"OFF","ON","ON","OFF"}){
                    if(!clickVisible(state))return false;
                    const bool expected=juce::String(state)=="ON";
                    if((fresh->apvts.getRawParameterValue(PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"on"))->load()>=.5f)!=expected)return false;
                }
            }
        }
        if(!click(*ui,"BAND 2")||!click(*ui,"BAND MODE"))return false;
        for(const auto& item:std::array<std::pair<const char*,const char*>,3>{{
                {"MONO","mono"},{"DECAY","decay"},{"LIMIT","limit_on"}}}){
            juce::TextButton* control=nullptr;
            for(auto* child:ui->getChildren())if(auto* b=dynamic_cast<juce::TextButton*>(child))
                if(b->getButtonText()==item.first&&b->isVisible())control=b;
            if(!control)return false;
            control->setToggleState(true,juce::sendNotificationSync);
            if(fresh->apvts.getRawParameterValue(
                   PRISMVSTAudioProcessor::bandTerritoryControlId(1,item.second))->load()<0.5f)
                return false;
            control->setToggleState(false,juce::sendNotificationSync);
        }
        // Ratio selection belongs to the selected band and survives session recall.
        if(!click(*ui,"BAND 4"))return false;
        juce::ComboBox* ratio=nullptr;
        for(auto* child:ui->getChildren())
            if(auto* c=dynamic_cast<juce::ComboBox*>(child);c&&c->isVisible()&&c->getItemText(0)=="AUTO")ratio=c;
        if(!ratio||ratio->getNumItems()!=8||ratio->getSelectedId()!=1){
            std::cerr<<"1.0.8.2: per-band ratio selector or AUTO default missing\n";return false;
        }
        ratio->setSelectedId(7,juce::sendNotificationSync); // 12:1
        const auto ratioId=PRISMVSTAudioProcessor::bandTerritoryControlId(3,"comp_ratio");
        if(fresh->apvts.getRawParameterValue(ratioId)->load()!=6.f){
            std::cerr<<"1.0.8.2: 12:1 ratio did not bind or recall\n";return false;
        }
        if(!click(*ui,"BAND 5")||ratio->getSelectedId()!=1
            ||!click(*ui,"BAND 4")||ratio->getSelectedId()!=7){
            std::cerr<<"1.0.8.2: ratio did not track selected band\n";return false;
        }
        juce::MemoryBlock ratioState;
        fresh->getStateInformation(ratioState);
        set(*fresh,ratioId,0);
        fresh->setStateInformation(ratioState.getData(),(int)ratioState.getSize());
        if(fresh->apvts.getRawParameterValue(ratioId)->load()!=6.f){
            std::cerr<<"1.0.8.2: 12:1 ratio did not bind or recall\n";return false;
        }
        // A stopped transport and quiet blocks must retain every band's high-water mark.
        juce::AudioBuffer<float> peakBlock(2,512);
        for(int i=0;i<32;++i){
            tone(peakBlock,i*512);
            // Fade the source to silence before checking hold. A discontinuity
            // from a running tone to zero creates valid peaks in other bands.
            if(i>=28)
                peakBlock.applyGainRamp(0,512,(32-i)/4.f,(31-i)/4.f);
            fresh->processBlock(peakBlock,midi);
        }
        std::array<float,7> held{};
        const auto high=fresh->getPeakHoldDb();
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
            held[(size_t)bandOrdinal]=fresh->getHeldBandPeakDb(bandOrdinal);
            if(held[(size_t)bandOrdinal]<=-140.f){
                std::cerr<<"1.0.8.2: no held signal in band "<<bandOrdinal+1<<'\n';return false;
            }
        }
        for(int i=0;i<32;++i){
            peakBlock.clear();
            fresh->processBlock(peakBlock,midi);
        }
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)
            if(held[(size_t)bandOrdinal]!=fresh->getHeldBandPeakDb(bandOrdinal)){
                std::cerr<<"1.0.8.2: band hold changed in silence in band "<<bandOrdinal+1<<'\n';return false;
            }
        if(high!=fresh->getPeakHoldDb()||!click(*ui,"RESET")||fresh->getPeakHoldDb()!=-144.f){
            std::cerr<<"1.0.8.2: output hold or RESET failed\n";return false;
        }
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)
            if(fresh->getHeldBandPeakDb(bandOrdinal)!=-144.f){
                std::cerr<<"1.0.8.2: RESET left a held peak in band "<<bandOrdinal+1<<'\n';return false;
            }
        std::cout<<"1.0.8.2: per-band ratio binding and recall, seven-band peak hold, and master RESET passed\n";
        click(*ui,"BAND 1");
        if(!click(*ui,"CARVE"))return false;
        for(auto* child:ui->getChildren())if(auto* b=dynamic_cast<juce::TextButton*>(child))
            if(b->getButtonText()=="DYNAMIC"&&b->isVisible())return false;
        click(*ui,"BAND MODE");
        auto hidden=PRISMVSTAudioProcessor::carveId(0,0,"threshold");
        if(fresh->apvts.getRawParameterValue(hidden)==nullptr)return false;
        set(*fresh,hidden,-37.2f);
        set(*fresh,PRISMVSTAudioProcessor::bandTerritoryControlId(0,"comp"),3);
        juce::MemoryBlock recalled;fresh->getStateInformation(recalled);
        auto restored=std::make_unique<PRISMVSTAudioProcessor>();
        restored->setStateInformation(recalled.getData(),(int)recalled.getSize());
        if(std::abs(restored->apvts.getRawParameterValue(hidden)->load()+37.2f)>.11f
           ||restored->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandTerritoryControlId(0,"comp"))->load()!=3)return false;
        std::cout<<"QUALITY 1.0.2: all ROOTs default OFF/0 dBFS; threshold gesture stays OFF; hidden CARVE threshold and selected compressor recall\n";
    }
    auto render=[&](int size){
        auto p=std::make_unique<PRISMVSTAudioProcessor>();
        set(*p,PRISMVSTAudioProcessor::bandTerritoryControlId(4,"comp"),4);
        set(*p,PRISMVSTAudioProcessor::bandTerritoryControlId(4,"threshold"),-38);
        set(*p,PRISMVSTAudioProcessor::bandTerritoryControlId(4,"onyx_tape"),30);
        set(*p,PRISMVSTAudioProcessor::carveId(4,0,"on"),1);
        set(*p,PRISMVSTAudioProcessor::carveId(4,0,"hz"),900);
        set(*p,PRISMVSTAudioProcessor::carveId(4,0,"depth"),9);
        set(*p,PRISMVSTAudioProcessor::carveId(4,0,"dynamic"),1);
        p->prepareToPlay(48000,512);
        std::vector<float> output;
        for(int start=0;start<8192;start+=size){
            const int count=juce::jmin(size,8192-start);
            juce::AudioBuffer<float> block(2,count);tone(block,start);
            p->processBlock(block,midi);
            output.insert(output.end(),block.getReadPointer(0),block.getReadPointer(0)+count);
        }
        return output;
    };
    const auto reference=render(512);
    for(int size:{1,31,127,1024,4096}){
        const auto output=render(size);
        for(size_t i=0;i<output.size();++i)
            if(std::abs(output[i]-reference[i])>2e-6f){
                std::cerr<<"SURGERY block partition mismatch: "<<size<<" at "<<i<<"\n";return false;
            }
    }
    std::cout<<"QUALITY: ROOT compression/ONYX/dynamic CARVE invariant across host buffer sizes\n";
    // Full production processor adapter, not just standalone Bands math:
    // OFF must bypass gain, dynamics, local mono/phase, both CARVE paths and
    // optical leveling while keeping the settings intact.
    const auto renderBandOff=[&](bool enabled,bool effects){
        auto fixture=std::make_unique<PRISMVSTAudioProcessor>();
        constexpr int bandOrdinal=4;
        const auto rid=[&](const char* suffix){return PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,suffix);};
        set(*fixture,"roots_engine_mode",1);
        set(*fixture,rid("on"),enabled?1.f:0.f);
        if(effects){
            set(*fixture,rid("gain_db"),9);
            set(*fixture,rid("dynamics_mode"),2);
            set(*fixture,rid("comp_offset"),-9);
            set(*fixture,rid("mono"),1);
            set(*fixture,rid("phase"),1);
            set(*fixture,rid("limit_on"),1);
            for(int slot=0;slot<2;++slot){
                set(*fixture,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"on"),1);
                set(*fixture,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"hz"),slot==0?900.f:1100.f);
                set(*fixture,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"q"),2);
                if(slot==0)set(*fixture,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"gain_db"),12);
                else set(*fixture,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"depth"),12);
            }
        }
        fixture->prepareToPlay(48000,512);
        juce::AudioBuffer<float> b(2,512);juce::MidiBuffer events;
        std::vector<float> samples;
        for(int n=0;n<64;++n){
            tone(b,n*512);
            fixture->processBlock(b,events);
            if(n>=56)for(int c=0;c<2;++c)for(int i=0;i<512;++i)
                samples.push_back(b.getSample(c,i));
        }
        if(effects&&fixture->apvts.getRawParameterValue(rid("gain_db"))->load()!=9.f)
            throw std::runtime_error("BAND OFF changed saved gain");
        return samples;
    };
    const auto neutralOff=renderBandOff(false,false);
    const auto effectsOff=renderBandOff(false,true);
    const auto effectsOn=renderBandOff(true,true);
    double offError=0,activeDifference=0;
    for(size_t i=0;i<neutralOff.size();++i){
        if(!std::isfinite(effectsOff[i])||!std::isfinite(effectsOn[i]))return false;
        offError=std::max(offError,std::abs((double)neutralOff[i]-effectsOff[i]));
        activeDifference=std::max(activeDifference,std::abs((double)neutralOff[i]-effectsOn[i]));
    }
    std::cout<<"WP02 processor OFF max error="<<offError<<" ON active difference="<<activeDifference<<"\n";
    if(offError>1.e-6||activeDifference<1.e-4)return false;


    {
        using P=PRISMVSTAudioProcessor;
        auto a=std::make_unique<P>(),b=std::make_unique<P>();
        for(auto* p:{a.get(),b.get()}){
            set(*p,"surgery_bypass",0);set(*p,"master_output_domain",0);
            for(int band=0;band<7;++band)
                set(*p,P::bandTerritoryControlId(band,"dynamics_mode"),1);
            set(*p,P::carveId(4,0,"on"),1);
            set(*p,P::carveId(4,0,"depth"),6);
            set(*p,P::carveId(4,0,"hz"),1000);
            set(*p,P::carveId(4,1,"on"),1);
            set(*p,P::carveId(4,1,"filter_type"),3);
            set(*p,P::carveId(4,1,"gain_db"),6);
            p->prepareToPlay(48000,512);
        }
        for(int band=0;band<7;++band)set(*b,P::bandTerritorySoloId(band),1);
        juce::AudioBuffer<float> x(2,512),y(2,512);
        double difference=0,reference=0,muted=0;
        for(int n=0;n<140;++n){
            if(n==70)set(*b,P::bandMuteId(4),1);
            for(int i=0;i<512;++i){
                const float s=float(.2*std::sin(2.*juce::MathConstants<double>::pi*1000.*(n*512+i)/48000.));
                for(int c=0;c<2;++c){x.setSample(c,i,s);y.setSample(c,i,s);}
            }
            a->processBlock(x,midi);b->processBlock(y,midi);
            for(int i=0;i<512;++i){
                if(n>=30&&n<70)difference=std::max(difference,std::abs(double(x.getSample(0,i))-y.getSample(0,i)));
                if(n>=120){reference+=std::pow(double(x.getSample(0,i)),2);muted+=std::pow(double(y.getSample(0,i)),2);}
            }
        }
        const double rejection=10.*std::log10(std::max(1e-30,muted)/std::max(1e-30,reference));
        std::cout<<"R11 MASTER null max "<<difference<<" MUTE dB "<<rejection<<'\n';
        if(difference>1e-6||rejection> -35.)return false;
    }
    auto p=std::make_unique<PRISMVSTAudioProcessor>();
    set(*p,"surgery_bypass",1);set(*p,"surgery_output_db",-12);
    set(*p,PRISMVSTAudioProcessor::bandTerritoryGainId(4),12);
    p->prepareToPlay(48000,64);
    juce::AudioBuffer<float> block(2,4097);tone(block,0);
    juce::AudioBuffer<float> dry;dry.makeCopyOf(block);
    p->processBlock(block,midi);
    for(int c=0;c<2;++c)
        if(std::memcmp(block.getReadPointer(c),dry.getReadPointer(c),4097*sizeof(float))!=0){
            std::cerr<<"SURGERY bypass not exact\n";return false;
        }
    juce::AudioBuffer<float> empty(2,0);p->processBlock(empty,midi);
    block.clear();block.setSample(0,0,std::numeric_limits<float>::quiet_NaN());
    block.setSample(1,0,std::numeric_limits<float>::infinity());
    p->processBlock(block,midi);
    for(int c=0;c<2;++c)for(int i=0;i<block.getNumSamples();++i)
        if(!std::isfinite(block.getSample(c,i)))return false;

    // A/B is an instance-level audition buffer; preset files are durable.
    const auto gain=PRISMVSTAudioProcessor::bandTerritoryGainId(4);
    set(*p,gain,3);p->copyComparison();set(*p,gain,8);p->switchComparison();
    if(std::abs(p->apvts.getRawParameterValue(gain)->load()-3)>0.01f)return false;
    p->switchComparison();
    if(std::abs(p->apvts.getRawParameterValue(gain)->load()-8)>0.01f)return false;
    auto preset=juce::File::getCurrentWorkingDirectory().getChildFile("quality-roundtrip.surgerypreset");
    if(!p->savePreset(preset))return false;
    set(*p,gain,-3);if(!p->loadPreset(preset))return false;
    if(std::abs(p->apvts.getRawParameterValue(gain)->load()-8)>0.01f)return false;
    auto bad=juce::File::getCurrentWorkingDirectory().getChildFile("quality-invalid.xml");
    bad.replaceWithText("<PARAMETERS/>");
    if(p->loadPreset(bad)||std::abs(p->apvts.getRawParameterValue(gain)->load()-8)>0.01f)return false;
    std::cout<<"QUALITY: exact dry bypass, oversized/empty buffers, A/B and preset roundtrips\n";

    // SOLO must audition ONYX and compression, not silently bypass either.
    auto soloEnergy=[&](bool effects){
        prism::bands::v2::Engine engine(48000);
        auto a=engine.get(8);a.hz=500;a.comp=effects?prism::bands::v2::Compressor::fet4:prism::bands::v2::Compressor::off;
        a.thresholdDb=-42;engine.config(8,a);auto z=engine.get(9);z.hz=2000;engine.config(9,z);
        engine.setSoloBandTerritory(4);double energy=0;
        juce::AudioBuffer<float> b(2,16384);tone(b,0);
        engine.process(b.getWritePointer(0),b.getWritePointer(1),16384);
        for(int i=8192;i<16384;++i)energy+=b.getSample(0,i)*b.getSample(0,i);
        return energy;
    };
    if(!(soloEnergy(true)<soloEnergy(false)*0.8)){
        std::cerr<<"SOLO did not audition compression\n";return false;
    }
    {
        prism::bands::v2::Engine engine(48000);
        auto config=engine.get(8);config.hz=500;config.tape=0.5;config.sparkle=0.5;
        engine.config(8,config);config=engine.get(9);config.hz=2000;engine.config(9,config);
        engine.setBandTerritoryGain(4,12);engine.setBandTerritoryMono(4,true);engine.setSoloBandTerritory(4);
        juce::AudioBuffer<float> b(2,32768);tone(b,0);
        engine.process(b.getWritePointer(0),b.getWritePointer(1),32768);
        double side=0;
        for(int i=16384;i<32768;++i)side=juce::jmax(side,std::abs((double)b.getSample(0,i)-b.getSample(1,i)));
        if(side>1e-6){std::cerr<<"Gain/ONYX reintroduced SIDE after MONO\n";return false;}
    }
    // Disabling a CARVE must fade to dry; re-enabling after silence must not emit old ringing.
    surgery::CarveEngine carve;carve.prepare(48000);
    surgery::CarveConfig config;config.enabled=true;config.hz=900;config.depthDb=24;config.q=40;
    carve.configure(4,0,config);tone(block,0);carve.process(block.getWritePointer(0),block.getWritePointer(1),4097);
    config.enabled=false;carve.configure(4,0,config);
    for(int n=0;n<8;++n){block.clear();carve.process(block.getWritePointer(0),block.getWritePointer(1),4097);}
    config.enabled=true;carve.configure(4,0,config);block.clear();
    carve.process(block.getWritePointer(0),block.getWritePointer(1),4097);
    if(block.getMagnitude(0,4097)>1e-8f){std::cerr<<"Stale CARVE state replayed\n";return false;}
    std::cout<<"QUALITY: SOLO processes dynamics; CARVE switching clears stale ringing\n";

    auto analyzer=std::make_unique<PRISMVSTAudioProcessor>();
    if(analyzer->wantsInputAnalysis()){
        std::cerr<<"R12.2: new instance must default to processed output\n";return false;
    }
    // Input spectrum is calibrated with the plugin powered on. Power OFF
    // now suspends FFT submission, so bypass is not a calibration source.
    set(*analyzer,"surgery_bypass",0);
    analyzer->setInputAnalysis(true);
    auto spectralPeak=[&](bool antiPhase){
        analyzer->prepareToPlay(48000,512);
        juce::AudioBuffer<float> b(2,512);
        for(int n=0;n<32;++n){
            for(int i=0;i<512;++i){
                const float x=(float)(0.2*std::sin((n*512+i)*750.0*juce::MathConstants<double>::twoPi/48000.0));
                b.setSample(0,i,x);b.setSample(1,i,antiPhase?-x:x);
            }
            analyzer->processBlock(b,midi);
        }
        std::array<float,PRISMVSTAudioProcessor::spectrumBins> spectrum;
        float maximum=-144;
        for(int attempt=0;attempt<100;++attempt){
            juce::Thread::sleep(10);analyzer->copySpectrum(spectrum);
            maximum=*std::max_element(spectrum.begin(),spectrum.end());
            if(maximum>-14.2f)break;
        }
        return maximum;
    };
    const float monoPeak=spectralPeak(false),antiPeak=spectralPeak(true);
    if(analyzer->getBandsMeter().correlation>-0.999)return false;
    if(std::abs(monoPeak+13.9794f)>0.3f||std::abs(antiPeak-monoPeak)>0.3f){
        std::cerr<<"Stereo analyzer calibration/phase failed: "<<monoPeak<<", "<<antiPeak<<"\n";return false;
    }
    std::array<float,PRISMVSTAudioProcessor::labBars> lab,peaks;
    analyzer->copyPrismLabBars(lab,peaks);
    if(std::abs(*std::max_element(lab.begin(),lab.end())+13.9794f)>0.5f){
        std::cerr<<"Visible analyzer Hann normalization incorrect\n";return false;
    }
    std::cout<<"QUALITY: calibrated stereo analyzer shows in-phase and anti-phase tones equally\n";
    // Distinguish raw input from processed output without resetting the FFT
    // between source switches. The frame tag must agree with its samples.
    {
        set(*analyzer,"surgery_output_db",-12.f);
        analyzer->setAnalyzerDomain(0);
        juce::AudioBuffer<float> source(2,512);
        int position=0;
        const auto acquire=[&](bool input,float target){
            analyzer->setInputAnalysis(input);
            for(int n=0;n<160;++n){
                for(int i=0;i<512;++i,++position){
                    const float x=float(.2*std::sin(position*750.*juce::MathConstants<double>::twoPi/48000.));
                    source.setSample(0,i,x);source.setSample(1,i,x);
                }
                analyzer->processBlock(source,midi);
                if(n%8==7){
                    juce::Thread::sleep(10);
                    int projection=0;scalpel::analysis::AnalyzerFrameContext context;
                    analyzer->copyPrismLabBars(lab,peaks,projection,&context);
                    const float maximum=*std::max_element(lab.begin(),lab.end());
                    if(n>=32&&context.current&&context.routing.input()==input&&projection==0&&
                       std::abs(maximum-target)<.6f)return true;
                }
            }
            std::cerr<<"EXCALIBUR analyzer source "<<input<<" expected "<<target<<" dB, measured "
                     <<*std::max_element(lab.begin(),lab.end())<<'\n';
            return false;
        };
        if(!acquire(true,-13.9794f)||!acquire(false,-25.9794f)||!acquire(true,-13.9794f))return false;
        set(*analyzer,"surgery_bypass",1.f);
        for(int n=0;n<4;++n){tone(source,n*512);analyzer->processBlock(source,midi);}
        if(analyzer->isAnalyzerFrameCurrent()){
            std::cerr<<"EXCALIBUR bypass retained a current analyzer frame\n";return false;
        }
        std::cout<<"EXCALIBUR INPUT/OUTPUT: live source switch, independent trim and suspended power-off analysis passed\n";
    }

    set(*p,"surgery_bypass",0);set(*p,gain,0);p->prepareToPlay(48000,512);
    for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal){
        set(*p,PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"comp"),4);
        set(*p,PRISMVSTAudioProcessor::bandTerritoryControlId(bandOrdinal,"onyx_tape"),20);
        for(int slot=0;slot<4;++slot){
            set(*p,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"on"),1);
            set(*p,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"depth"),6);
            set(*p,PRISMVSTAudioProcessor::carveId(bandOrdinal,slot,"dynamic"),1);
        }
    }
    juce::AudioBuffer<float> stress(2,512);
    double elapsed=0;
    for(int n=0;n<120;++n){
        tone(stress,n*512);
        if(n%8==0){
            set(*p,PRISMVSTAudioProcessor::carveId(4,0,"q"),n%16==0?96.0f:0.3f);
            set(*p,PRISMVSTAudioProcessor::carveId(4,0,"hz"),n%16==0?520.0f:1800.0f);
        }
        startAllocationProbe();
        const auto start=std::chrono::steady_clock::now();
        p->processBlock(stress,midi);
        elapsed+=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        if(finishAllocationProbe()!=0){std::cerr<<"Audio callback allocated C++ heap storage\n";return false;}
        for(int c=0;c<2;++c)for(int i=0;i<512;++i)
            if(!std::isfinite(stress.getSample(c,i)))return false;
    }
    std::cout<<"QUALITY: no C++ new allocations in 120 stressed audio callbacks; elapsed/audio ratio "
             <<elapsed/(120.0*512.0/48000.0)<<" (machine-specific wall time, not a DAW CPU guarantee)\n";
    if(!p->savePreset(preset))return false;
    auto restored=std::make_unique<PRISMVSTAudioProcessor>();
    if(!restored->loadPreset(preset))return false;
    for(auto* base:p->getParameters()){
        const auto* parameter=dynamic_cast<juce::RangedAudioParameter*>(base);
        if(parameter==nullptr)continue;
        const auto* recalled=restored->apvts.getParameter(parameter->paramID);
        if(recalled==nullptr||std::abs(recalled->getValue()-parameter->getValue())>1e-6f){
            std::cerr<<"Preset lost parameter "<<parameter->paramID<<"\n";return false;
        }
    }
    auto oldState=p->apvts.copyState();
    for(int i=oldState.getNumChildren();--i>=0;){
        const auto id=oldState.getChild(i).getProperty("id").toString();
        if(id=="surgery_bypass"||id=="surgery_output_db"||id.endsWith("_comp_ratio")||id.endsWith("_mute"))oldState.removeChild(i,nullptr);
        else if(id==PRISMVSTAudioProcessor::bandTerritoryControlId(0,"on"))oldState.getChild(i).setProperty("value",0.f,nullptr);
    }
    auto legacy=juce::File::getCurrentWorkingDirectory().getChildFile("quality-legacy.surgerypreset");
    if(!oldState.createXml()->writeTo(legacy))return false;
    auto oldRecall=std::make_unique<PRISMVSTAudioProcessor>();
    set(*oldRecall,"surgery_output_db",-6);set(*oldRecall,"surgery_bypass",1);
    if(!oldRecall->loadPreset(legacy)||std::abs(oldRecall->apvts.getRawParameterValue("surgery_output_db")->load())>0.001f)
        return false;
    if(oldRecall->apvts.getRawParameterValue("surgery_bypass")->load()>0.5f)return false;
    if(oldRecall->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandTerritoryControlId(0,"comp_ratio"))->load()!=0.f)return false;
    if(oldRecall->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandMuteId(0))->load()<.5f||oldRecall->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandTerritoryControlId(0,"on"))->load()>=.5f)return false;
    // A newly saved OFF without MUTE must not be migrated into a mute.
    set(*oldRecall,PRISMVSTAudioProcessor::bandMuteId(0),0);
    if(!oldRecall->savePreset(legacy)||!oldRecall->loadPreset(legacy)||oldRecall->apvts.getRawParameterValue(PRISMVSTAudioProcessor::bandMuteId(0))->load()>=.5f)return false;
    // Transitional WP-02 state must recall the canonical BAND ID, without
    // exposing a second host parameter or reinterpreting explicit OFF.
    auto transitional=oldRecall->apvts.copyState().createXml();
    const auto canonical=PRISMVSTAudioProcessor::bandMuteId(0);
    auto* formerMute=transitional->getChildByAttribute("id",canonical);
    if(!formerMute)return false;
    formerMute->setAttribute("id",PRISMVSTAudioProcessor::bandTerritoryControlId(0,"mute"));
    formerMute->setAttribute("value",0.f);
    set(*oldRecall,canonical,1);
    if(!transitional->writeTo(legacy)||!oldRecall->loadPreset(legacy)||oldRecall->apvts.getRawParameterValue(canonical)->load()>=.5f)return false;
    formerMute->setAttribute("value",1.f);
    if(!transitional->writeTo(legacy)||!oldRecall->loadPreset(legacy)||oldRecall->apvts.getRawParameterValue(canonical)->load()<.5f)return false;
    formerMute->setAttribute("value","NaN");
    if(!transitional->writeTo(bad)||oldRecall->loadPreset(bad))return false;
    auto poisoned=p->apvts.copyState().createXml();
    poisoned->getChildByAttribute("id",gain)->setAttribute("value","NaN");
    if(!poisoned->writeTo(bad)||p->loadPreset(bad))return false;
    std::cout<<"QUALITY: every host parameter survives preset recall; old states default to unity output\n";

    // Exercise all actual interface modes and themes without changing their architecture.
    set(*p,"surgery_bypass",0);set(*p,gain,0);p->prepareToPlay(48000,512);
    juce::Random previewNoise(44017);double lowNoise=0,midNoise=0;
    for(int n=0;n<12;++n){
        for(int i=0;i<block.getNumSamples();++i){
            const double white=previewNoise.nextFloat()*2-1;
            lowNoise+=.018*(white-lowNoise);midNoise+=.16*(white-midNoise);
            const auto sample=(float)(.7*lowNoise+.13*midNoise+.018*white
                +.06*std::sin((n*block.getNumSamples()+i)*juce::MathConstants<double>::twoPi*110/48000));
            block.setSample(0,i,sample);block.setSample(1,i,sample*.85f);
        }
        p->processBlock(block,midi);
    }
    juce::Thread::sleep(40); // bounded analyzer handoff for deterministic screenshot data
    set(*p,"aura_color",1);set(*p,"sonar_weather_mode",0);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    const char* modes[]={"BAND MODE","CARVE","ANALYZE"};
    for(int theme=0;theme<1;++theme){
        for(int mode=0;mode<3;++mode){
            if(!click(*editor,modes[mode]))return false;
            const int width=theme==0?1120:840;
            editor->setSize(width,theme==0?755:610);
            auto snapshot=editor->createComponentSnapshot(editor->getLocalBounds());
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-"+juce::String(theme)+"-"+modes[mode]+".png");
            juce::FileOutputStream stream(file);stream.setPosition(0);stream.truncate();
            if(!juce::PNGImageFormat().writeImageToStream(snapshot,stream))return false;
            if(theme==0&&mode==2){
                juce::TextButton* sonar=nullptr;
                for(auto* child:editor->getChildren())if(auto* button=dynamic_cast<juce::TextButton*>(child))
                    if(button->getButtonText()=="HEAT MAP")sonar=button;
                if(sonar==nullptr||!sonar->getToggleState())return false;
                sonar->setToggleState(false,juce::sendNotificationSync);
                juce::Thread::sleep(40);juce::Timer::callPendingTimersSynchronously();
                if(p->apvts.getRawParameterValue("aura_color")->load()>.5f)return false;
                auto off=editor->createComponentSnapshot(editor->getLocalBounds());
                int changed=0;
                for(int y=180;y<460;++y)for(int x=120;x<990;++x)
                    if(snapshot.getPixelAt(x,y)!=off.getPixelAt(x,y))++changed;
                if(changed<5000){std::cerr<<"SONAR ON has no visible heatmap: "<<changed<<" pixels\n";return false;}
                juce::FileOutputStream offFile(juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-sonar-OFF.png"));
                offFile.setPosition(0);offFile.truncate();
                if(!juce::PNGImageFormat().writeImageToStream(off,offFile))return false;
                sonar->setToggleState(true,juce::sendNotificationSync);
                juce::Thread::sleep(40);juce::Timer::callPendingTimersSynchronously();
                if(p->apvts.getRawParameterValue("aura_color")->load()<.5f)return false;
                std::cout<<"QUALITY 1.0.3: SONAR button enables visible full-spectrum fill ("<<changed<<" pixels), OFF hides it\n";
            }
            if(theme==0&&mode==0){
                juce::TextButton* xray=nullptr;
                for(auto* child:editor->getChildren())
                    if(auto* b=dynamic_cast<juce::TextButton*>(child))
                        if(b->getButtonText()=="X-RAY")xray=b;
                if(!xray)return false;
                xray->setToggleState(true,juce::sendNotificationSync);
                juce::Thread::sleep(40);
                juce::Timer::callPendingTimersSynchronously();
                auto mercury=editor->createComponentSnapshot(editor->getLocalBounds());
                xray->setToggleState(false,juce::sendNotificationSync);
                juce::Thread::sleep(40);
                juce::Timer::callPendingTimersSynchronously();
                auto plain=editor->createComponentSnapshot(editor->getLocalBounds());
                int difference=0;
                for(int y=190;y<460;++y)for(int x=140;x<970;++x)
                    if(mercury.getPixelAt(x,y)!=plain.getPixelAt(x,y))++difference;
                // TRACE intentionally changes only the contour, not thousands
                // of interior pixels. The frozen five-material test in
                // SurgeryWeatherUITests independently requires exact body
                // bitmap invariance and a nonempty contour-sized difference.
                if(difference==0||difference>830*270/12){
                    std::cerr<<"X-RAY TRACE button difference outside expected bound: "<<difference<<" pixels\n";return false;
                }
                std::cout<<"SCALPEL X-RAY TRACE: button changed "<<difference<<" graph pixels\n";
            }
            if(theme==0&&mode==1){
                auto highDpi=editor->createComponentSnapshot(editor->getLocalBounds(),true,2.0f);
                auto file2=juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-CARVE-2x.png");
                juce::FileOutputStream stream2(file2);stream2.setPosition(0);stream2.truncate();
                if(!juce::PNGImageFormat().writeImageToStream(highDpi,stream2))return false;
            }
            if(theme==0){
                editor->setSize(840,610);
                auto minimum=editor->createComponentSnapshot(editor->getLocalBounds());
                auto minFile=juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-rack-min-"+juce::String(modes[mode])+".png");
                juce::FileOutputStream minStream(minFile);minStream.setPosition(0);minStream.truncate();
                if(!juce::PNGImageFormat().writeImageToStream(minimum,minStream))return false;
                editor->setSize(width,755);
            }
        }
    }
    // The legacy regression screenshots deliberately use a taller 1120x755
    // host rectangle to test letterboxing. Also capture the actual shipped
    // 16:9 editor size so visual review cannot mistake fixture padding for
    // the production Scalpel hardware proportions.
    set(*p,"scalpel_xray",1);
    editor->setSize(1344,756);
    juce::Thread::sleep(40);juce::Timer::callPendingTimersSynchronously();
    // Each hardware menu gets a native-size regression photograph.
    for(const auto* tab:{"BAND MODE","CARVE","ANALYZE"}){
        if(!click(*editor,tab))return false;
        juce::Timer::callPendingTimersSynchronously();
        const auto native=editor->createComponentSnapshot(editor->getLocalBounds());
        const auto out=juce::File::getCurrentWorkingDirectory()
            .getChildFile("scalpel-ui-default-1344x756-"+juce::String(tab)+".png");
        juce::FileOutputStream stream(out);stream.setPosition(0);stream.truncate();
        if(!juce::PNGImageFormat().writeImageToStream(native,stream))return false;
    }
    // Recovery comparison uses a fresh, silent instance, with no mutated
    // CARVE fixture parameters. The analyzer remains genuinely live.
    {
        std::unique_ptr<juce::AudioProcessor> fresh(createPluginFilter());
        std::unique_ptr<juce::AudioProcessorEditor> review(fresh->createEditor());
        review->setSize(1344,756);
        if(!click(*review,"ANALYZE"))return false;
        juce::Timer::callPendingTimersSynchronously();
        const auto capture=review->createComponentSnapshot(review->getLocalBounds());
        juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile("scalpel-ui-recovery-ANALYZE-1344x756.png"));
        if(!juce::PNGImageFormat().writeImageToStream(capture,out))return false;
        // Switching a page must never change the editor or shared chrome.
        // Check actual component bounds/transforms, not authored constants.
        for(const auto size:std::array<juce::Point<int>,3>{{{896,504},{1344,756},{1792,1008}}}){
            review->setSize(size.x,size.y);
            if(!click(*review,"BAND MODE"))return false;
            struct Frame {juce::Component* component;juce::Rectangle<int> bounds;juce::AffineTransform transform;};
            std::vector<Frame> chrome;
            for(auto* child:review->getChildren()){
                bool shared=dynamic_cast<BandsGraph*>(child)!=nullptr;
                if(auto* b=dynamic_cast<juce::TextButton*>(child)){
                    const auto name=b->getButtonText();
                    shared=name.startsWith("BAND ")||name=="CARVE"||
                        name=="ANALYZE"||name=="X-RAY"||name=="RESET";
                }
                if(shared)chrome.push_back({child,child->getBounds(),child->getTransform()});
            }
            for(const auto* tab:{"CARVE","ANALYZE","BAND MODE"}){
                if(!click(*review,tab))return false;
                if(review->getWidth()!=size.x||review->getHeight()!=size.y)return false;
                for(const auto& frame:chrome)
                    if(frame.component->getBounds()!=frame.bounds||frame.component->getTransform()!=frame.transform){
                        std::cerr<<"Page switch moved shared UI chrome: "<<tab<<'\n';return false;
                    }
            }
        }
        std::cout<<"Page-switch geometry invariant passed at minimum, native and maximum sizes\n";
    }
    click(*editor,"ANALYZE");
    editor->setSize(1120,755);
    // Old host/state theme values must never switch away from the current rack.
    if(!click(*editor,"FREEZE"))return false;
    juce::Thread::sleep(40);juce::Timer::callPendingTimersSynchronously();
    // Legacy themes must leave Scalpel's HARDWARE/CONTROLS unchanged.
    // The analyzer is independently animated visual telemetry, and its
    // X-RAY/FREEZE behavior is checked separately: a full-frame byte-for-
    // byte comparison wrongly reports a legacy theme regression whenever
    // a fresh graphic surface is rasterized between screenshots.
    juce::Rectangle<int> liveLens;
    for(auto* child:editor->getChildren())
        if(auto* graph=dynamic_cast<BandsGraph*>(child))
            liveLens=editor->getLocalArea(graph,graph->getLocalBounds()).reduced(3);
    if(liveLens.isEmpty())return false;
    // JUKE and SYMBIOTE are independent material telemetry. Hold the exact
    // renderer inputs for each capture, including an energized dial and a
    // refracted offset. This retains exact pixel equality over every dial
    // face, pointer, ring, readout and static control outside the live lens.
    auto* material=dynamic_cast<SurgeryLookAndFeel*>(&editor->getLookAndFeel());
    if(!material){std::cerr<<"QUALITY: expected Scalpel look and feel for theme proof\n";return false;}
    for(float level:{0.f,.63f}){
        const auto captureHeldMaterial=[&](){
            material->setDialMaterial(level,level>0.f?2.f:0.f,level>0.f?-1.f:0.f,3.25f);
            return editor->createComponentSnapshot(editor->getLocalBounds());
        };
        const auto rackReference=captureHeldMaterial();
        for(int legacy=0;legacy<4;++legacy){
            set(*p,"surgery_theme",(float)legacy);
            juce::Thread::sleep(40);juce::Timer::callPendingTimersSynchronously();
            const auto recalled=captureHeldMaterial();
            for(auto* child:editor->getChildren())if(auto* button=dynamic_cast<juce::TextButton*>(child))
                if(button->getButtonText().startsWith("THEME"))return false;
            for(int y=0;y<rackReference.getHeight();++y)for(int x=0;x<rackReference.getWidth();++x){
                if(liveLens.contains(x,y))continue;
                if(rackReference.getPixelAt(x,y)!=recalled.getPixelAt(x,y)){
                    std::cerr<<"Legacy theme changed held UI chrome at "<<x<<','<<y
                             <<" level="<<level<<" legacy="<<legacy<<"\n";
                    return false;
                }
            }
        }
    }
    // Return material ownership to the editor's normal timer.
    juce::Thread::sleep(40);juce::Timer::callPendingTimersSynchronously();
    std::cout<<"QUALITY: legacy theme preserves idle and energized JUKE pixel invariants\n";
    if(!verifyUI104(*p,*editor)){std::cerr<<"QUALITY: UI104 failed\n";return false;}
    if(!verifyUI105(*p,*editor)){std::cerr<<"QUALITY: UI105 failed\n";return false;}
    if(!verifyUI106(*p,*editor)){std::cerr<<"QUALITY: UI106 failed\n";return false;}
    std::cout<<"QUALITY: all three modes rendered; legacy theme values preserve the rack\n";
    return true;
}


bool runOmnisRailTests(){auto p=std::make_unique<PRISMVSTAudioProcessor>();p->prepareToPlay(48000,512);std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor());return verifyUI105(*p,*e)&&verifyUI106(*p,*e);}
