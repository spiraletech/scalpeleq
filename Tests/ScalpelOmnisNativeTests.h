#pragma once
#include "../Source/RootsEditor.h"
#include <fstream>
#include <iostream>
#include <ctime>

inline bool verifyScalpelOmnisNative(){
    const auto fail=[](int line){std::cerr<<"OMNIS native regression at "<<line<<'\n';return false;};
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    const auto save=[&](const juce::Image& im,const juce::String& name){juce::FileOutputStream f(juce::File::getCurrentWorkingDirectory().getChildFile(name));f.setPosition(0);f.truncate();return juce::PNGImageFormat{}.writeImageToStream(im,f);};
    // A/B render isolates JUKE to tick pixels, not the face or pointer.
    const auto tickFrame=[](float energy){
        juce::Image im(juce::Image::ARGB,136,136,true,juce::SoftwareImageType{});
        juce::Graphics g(im);
        scalpel::omnis::rotary(g,{68.f,68.f},scalpel::omnis::RotaryGeometry::outer,.5,true,false,energy,0,0,0,true);
        return im;
    };
    const auto silent=tickFrame(0.f),energized=tickFrame(.75f);
    int changedTicks=0;
    for(int y=0;y<136;++y)for(int x=0;x<136;++x){
        if(silent.getPixelAt(x,y)==energized.getPixelAt(x,y))continue;
        const auto dx=x-68,dy=y-68;
        if(dx*dx+dy*dy<55*55||dx*dx+dy*dy>63*63)return fail(__LINE__);
        ++changedTicks;
    }
    if(changedTicks<20||!save(silent,"omnis-tick-juke-idle.png")||!save(energized,"omnis-tick-juke-active.png"))return fail(__LINE__);
    auto p=std::make_unique<PRISMVSTAudioProcessor>();p->prepareToPlay(48000,512);
    auto set=[&](const juce::String& id,float value){auto* v=p->apvts.getParameter(id);if(!v)return fail(__LINE__);v->setValueNotifyingHost(v->convertTo0to1(value));return true;};
    const auto now=juce::Time::getMillisecondCounterHiRes();
    std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor());e->setSize(1344,786);e->addToDesktop(0);e->setVisible(true);pump(60);
    std::ofstream log("omnis-native-evidence.txt");
    log<<"Platform="<<juce::SystemStats::getOperatingSystemName()<<"\nFont="<<scalpel::omnis::face()<<"\nHeaderFont="<<scalpel::omnis::face(true)<<"\nEditorInitAndFirstPumpMs="<<juce::Time::getMillisecondCounterHiRes()-now<<'\n';
    auto button=[&](const juce::String& label)->juce::Button*{for(auto* c:e->getChildren())if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getButtonText()==label)return b;return nullptr;};
    auto click=[&](const juce::String& label){auto* b=button(label);if(!b||!b->onClick)return fail(__LINE__);if(b->getClickingTogglesState())b->setToggleState(!b->getToggleState(),juce::dontSendNotification);b->onClick();return true;};
    // Exact B-COMMAND embedded assets must be valid software-backed images.
    for(bool heat:{true,false}){
        const auto& glyph=scalpel::omnis::analyzeCommandGlyph(heat);
        if(!glyph.isValid()||glyph.getWidth()!=256||glyph.getHeight()!=256)return fail(__LINE__);
        int minX=256,minY=256,maxX=-1,maxY=-1;
        for(int y=0;y<256;++y)for(int x=0;x<256;++x)
            if(glyph.getPixelAt(x,y).getAlpha()>128){
                minX=std::min(minX,x);minY=std::min(minY,y);
                maxX=std::max(maxX,x);maxY=std::max(maxY,y);
            }
        if(maxX<minX||maxY<minY||maxX-minX<100||maxY-minY<100)return fail(__LINE__);
    }
    if(!button("GRAPH POWER"))return fail(__LINE__);
    const auto powerCentre=button("GRAPH POWER")->localPointToGlobal(button("GRAPH POWER")->getLocalBounds().getCentre());
    if(e->getComponentAt(e->getLocalPoint(nullptr,powerCentre))!=button("GRAPH POWER"))return fail(__LINE__);
    const auto benchmark=[&](const char* stage,bool audio,bool motion){
        const auto wall=juce::Time::getMillisecondCounterHiRes();const auto cpu=std::clock();int frames=0;
        juce::AudioBuffer<float> buffer(2,512);juce::MidiBuffer midi;
        while(juce::Time::getMillisecondCounterHiRes()-wall<1000){
            if(audio){for(int c=0;c<2;++c)for(int i=0;i<512;++i)buffer.setSample(c,i,.1f*std::sin(.043f*(frames*512+i)));p->processBlock(buffer,midi);}
            if(motion&&frames%4==0)click(frames%8==0?"CARVE":"ANALYZE");
            pump(16);++frames;
        }
        const double wallMs=juce::Time::getMillisecondCounterHiRes()-wall;
        const double cpuMs=1000.*(std::clock()-cpu)/CLOCKS_PER_SEC;
        log<<"MEASURE "<<stage<<" wallMs="<<wallMs<<" processCpuMs="<<cpuMs<<" cpuOneCorePercent="<<cpuMs/wallMs*100.<<" iterations="<<frames<<'\n';
    };
    benchmark("idle",false,false);benchmark("active-analyzer",true,false);
    set("sonar_reduced_motion",0);benchmark("transitions-with-analyzer",true,true);
    set("sonar_reduced_motion",1);click("BAND MODE");pump(40);
    // Live APVTS restoration/automation feeds the existing attachments.
    for(const auto* mode:{"BAND MODE","CARVE","ANALYZE"}){
        if(!click(mode))return fail(__LINE__);pump(40);
        if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-"+juce::String(mode).replaceCharacter(' ','-')+"-1344x786.png"))return fail(__LINE__);
        for(auto* child:e->getChildren())if(auto* s=dynamic_cast<juce::Slider*>(child);s&&s->isVisible()&&s->getComponentID()!="master-output-trim"){
            const auto r=s->getBounds();if(std::abs(r.getY()+scalpel::omnis::controls::localRotaryY-scalpel::omnis::controls::rotaryCentreY)>.001f||r.getWidth()!=168)return fail(__LINE__);
            auto* dial=dynamic_cast<SurgeryFineWheelSlider*>(s);
            if(!dial||dial->travel(false)<900||dial->travel(true)<=dial->travel(false)||s->getTooltip().isNotEmpty())return fail(__LINE__);
            if(s->getComponentID()=="band-gain-dial"&&(dial->travel(false)!=1200||dial->travel(true)!=12000))return fail(__LINE__);
            if(s->isEnabled()){
                juce::Label* label=nullptr;
                for(auto* part:s->getChildren())if(auto* l=dynamic_cast<juce::Label*>(part))label=l;
                if(!label)return fail(__LINE__);
                const auto value=s->getValue();const auto original=label->getText();
                const auto numeric=original.retainCharacters("0123456789.+-");
                const auto idleBounds=label->getBounds();
                const auto idle=label->createComponentSnapshot(label->getLocalBounds());
                s->showTextBox();
                auto* entry=label->getCurrentTextEditor();
                if(!entry||entry->getComponentID()!="scalpel-direct-entry"
                    ||entry->getBounds()!=label->getLocalBounds()||label->getBounds()!=idleBounds
                    ||s->getBounds()!=r||entry->getText()!=numeric||entry->getHighlightedRegion().getLength()!=numeric.length())return fail(__LINE__);
                const auto editing=label->createComponentSnapshot(label->getLocalBounds());
                const auto caretX=scalpel::omnis::numericCaretX(label->getLocalBounds().toFloat(),numeric.length(),0);
                int caretPixels=0;
                for(int y=0;y<idle.getHeight();++y)for(int x=0;x<idle.getWidth();++x){
                    if(idle.getPixelAt(x,y)==editing.getPixelAt(x,y))continue;
                    if(std::abs(float(x)-caretX)>2.f){
                        std::cerr<<"OMNIS inline entry moved glyph/paint at "<<x<<','<<y<<" for "<<mode<<' '<<original<<'\n';
                        return fail(__LINE__);
                    }
                    ++caretPixels;
                }
                if(caretPixels<8||caretPixels>80||s->getValue()!=value)return fail(__LINE__);
                const auto tag=juce::String(mode).replaceCharacter(' ','-')+"-"+juce::String(r.getX());
                if(!save(idle,"omnis-entry-idle-"+tag+".png")||!save(editing,"omnis-entry-active-"+tag+".png"))return fail(__LINE__);
                if(s->getComponentID()=="band-gain-dial"&&!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-direct-entry.png"))return fail(__LINE__);
                // Clicking then accepting an unchanged rounded display must never
                // re-quantize the actual host parameter.
                s->hideTextBox(false);
                if(s->getValue()!=value||label->getText()!=original)return fail(__LINE__);
                // Cancellation and invalid partial input are also lossless.
                s->showTextBox();entry=label->getCurrentTextEditor();if(!entry)return fail(__LINE__);
                entry->setText("12",false);s->hideTextBox(true);
                if(s->getValue()!=value)return fail(__LINE__);
                s->showTextBox();entry=label->getCurrentTextEditor();if(!entry)return fail(__LINE__);
                entry->setText("-",false);s->hideTextBox(false);
                if(s->getValue()!=value)return fail(__LINE__);
                // Use each slider's real formatting/parser/range to choose a
                // legal target, then type through the native replacement selection.
                const auto target=s->getTextFromValue(s->getMinimum()).retainCharacters("0123456789.+-");
                s->setValue(s->getValueFromText(target),juce::sendNotificationSync);
                const double expected=s->getValue();s->setValue(value,juce::sendNotificationSync);
                s->showTextBox();entry=label->getCurrentTextEditor();if(!entry)return fail(__LINE__);
                entry->insertTextAtCaret(target);
                if(entry->getText()!=target||s->getValue()!=value)return fail(__LINE__);
                // Exercise the actual native Return listener, not just hideTextBox.
                entry->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));pump(30);
                if(std::abs(s->getValue()-expected)>1.e-6)return fail(__LINE__);
                s->setValue(value,juce::sendNotificationSync);
                log<<"PASS inline numeric entry "<<mode<<' '<<original<<" caretPixels="<<caretPixels<<'\n';
            }
            const auto before=s->getValue();s->setValue(s->getMinimum(),juce::sendNotificationSync);
            if(!save(s->createComponentSnapshot(s->getLocalBounds()),"omnis-rotary-"+juce::String(r.getX())+"-"+juce::String(mode).replaceCharacter(' ','-')+"-min.png"))return fail(__LINE__);
            s->setValue(s->getMaximum(),juce::sendNotificationSync);
            if(!save(s->createComponentSnapshot(s->getLocalBounds()),"omnis-rotary-"+juce::String(r.getX())+"-"+juce::String(mode).replaceCharacter(' ','-')+"-max.png"))return fail(__LINE__);
            s->setValue(before,juce::sendNotificationSync);
        }
    }
    // Native color and intensity evidence driven by real audio, with BAND
    // 1 selected, the gain control still at its unchanged parameter value.
    if(!click("BAND MODE")||!click("BAND 1"))return fail(__LINE__);
    juce::Slider* gainDial=nullptr;
    for(auto* child:e->getChildren())if(child->getComponentID()=="band-gain-dial")gainDial=dynamic_cast<juce::Slider*>(child);
    if(!gainDial)return fail(__LINE__);
    const auto priorGain=gainDial->getValue();
    juce::AudioBuffer<float> liquidAudio(2,512);juce::MidiBuffer liquidMidi;
    for(int block=0;block<72;++block){
        for(int i=0;i<512;++i){
            const float x=.22f*std::sin(float(2.*std::numbers::pi*40.*(block*512+i)/48000.));
            liquidAudio.setSample(0,i,x);liquidAudio.setSample(1,i,x);
        }
        p->processBlock(liquidAudio,liquidMidi);pump(5);
    }
    if(gainDial->getValue()!=priorGain||!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-R10-juke-live.png"))return fail(__LINE__);
    std::vector<float> parameters;for(auto* v:p->getParameters())parameters.push_back(v->getValue());
    const auto powerMatches=[&](bool powered){
        const auto* b=button("GRAPH POWER");
        const auto* value=p->apvts.getRawParameterValue("surgery_bypass");
        return b&&value&&b->getToggleState()==powered
            &&(value->load()<0.5f)==powered;
    };
    if(!powerMatches(true))return fail(__LINE__);
    if(!click("GRAPH POWER")||!powerMatches(false))return fail(__LINE__);pump(int(scalpel::omnis::PowerScreenLifecycle::shutdownDurationMs)+80);
    if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-graph-standby.png"))return fail(__LINE__);
    if(!click("GRAPH POWER")||!powerMatches(true))return fail(__LINE__);pump(35);
    if(!set("sonar_reduced_motion",0))return fail(__LINE__);
    // Actual time-based native frames, not generated animation illustrations.
    if(!click("GRAPH POWER")||!powerMatches(false))return fail(__LINE__);pump(1000);
    if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-CRT-collapse.png"))return fail(__LINE__);
    if(!click("GRAPH POWER")||!powerMatches(true))return fail(__LINE__);pump(900);
    if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-CRT-ignition.png"))return fail(__LINE__);
    pump(300);if(!click("BAND MODE"))return fail(__LINE__);pump(100);
    if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-MONOLITH-collapse.png"))return fail(__LINE__);
    for(int i=0;i<100;++i){if(!click(i%2?"CARVE":"ANALYZE"))return fail(__LINE__);pump(1);}pump(700);
    if(!button("CARVE")->getToggleState()||button("ANALYZE")->getToggleState())return fail(__LINE__);
    if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-MONOLITH-resolved.png"))return fail(__LINE__);
    for(size_t i=0;i<parameters.size();++i){auto* v=p->getParameters()[(int)i];if(v==p->apvts.getParameter("sonar_reduced_motion"))continue;if(v->getValue()!=parameters[i])return fail(__LINE__);}
    log<<"PASS POWER toggles host bypass only; 100 interrupted transitions preserve audio settings\n";
    // Repeated editor ownership/lifecycle with active animations.
    e.reset();for(int i=0;i<20;++i){e.reset(p->createEditor());
        if(!click("CARVE")||!click("GRAPH POWER"))return fail(__LINE__);
        pump(1);e.reset();}
    log<<"PASS 20 editor lifecycle iterations\n";
    std::ofstream raw("omnis-audio.f32",std::ios::binary);
    // Reproducible signal fixture used for a separate baseline binary comparison.
    juce::MidiBuffer midi;juce::AudioBuffer<float> audio(2,512);
    for(int block=0;block<40;++block){for(int c=0;c<2;++c)for(int i=0;i<512;++i)audio.setSample(c,i,.1f*std::sin(.043f*(block*512+i)));p->processBlock(audio,midi);for(int c=0;c<2;++c)raw.write((char*)audio.getReadPointer(c),512*sizeof(float));}
    log<<"Signal=stereo .1*sin(.043*n), 48000 Hz, 40x512 frames; separate baseline comparison required\n";
    raw.close();
    // Exercise actual POWER -> APVTS -> audio and host -> POWER paths.
    // Run after the protected baseline audio capture, so the fixture above
    // remains identical to ET017.
    e.reset(p->createEditor());
    if(!powerMatches(true)||!set("surgery_output_db",-12.f))return fail(__LINE__);
    if(!set("surgery_bypass",1.f))return fail(__LINE__);pump(60);
    if(!powerMatches(false))return fail(__LINE__);
    if(!set("surgery_bypass",0.f))return fail(__LINE__);pump(60);
    if(!powerMatches(true))return fail(__LINE__);
    juce::AudioBuffer<float> fixture(2,4096),processed(2,4096);
    for(int i=0;i<fixture.getNumSamples();++i){
        fixture.setSample(0,i,.1f*std::sin(.043f*i));
        fixture.setSample(1,i,.07f*std::cos(.037f*i));
    }
    const auto render=[&]{processed.makeCopyOf(fixture);p->processBlock(processed,midi);};
    render();
    bool wetDiffers=false;
    for(int c=0;c<2;++c)for(int i=1024;i<fixture.getNumSamples();++i)
        wetDiffers|=std::abs(processed.getSample(c,i)-fixture.getSample(c,i))>1.e-5f;
    if(!wetDiffers)return fail(__LINE__);
    if(!click("GRAPH POWER")||!powerMatches(false))return fail(__LINE__);
    render();
    // Five milliseconds = 240 samples at 48 kHz. Allow the full ramp.
    for(int c=0;c<2;++c)for(int i=240;i<fixture.getNumSamples();++i)
        if(processed.getSample(c,i)!=fixture.getSample(c,i))return fail(__LINE__);
    e.reset();e.reset(p->createEditor());
    if(!powerMatches(false))return fail(__LINE__);
    if(!click("GRAPH POWER")||!powerMatches(true))return fail(__LINE__);
    render();
    wetDiffers=false;
    for(int c=0;c<2;++c)for(int i=1024;i<fixture.getNumSamples();++i)
        wetDiffers|=std::abs(processed.getSample(c,i)-fixture.getSample(c,i))>1.e-5f;
    if(!wetDiffers||!set("surgery_output_db",0.f))return fail(__LINE__);
    log<<"PASS visible POWER bypass, exact dry after ramp, wet restoration, host automation and editor reopen\n";
    // Real peers: an active readout must not leave the message dispatcher modal.
    e.reset();
    juce::TextButton neighbor("host neighbor");
    neighbor.setBounds(30,30,160,42);neighbor.addToDesktop(0);neighbor.setVisible(true);
    for(int i=0;i<8;++i){
        e.reset(p->createEditor());e->setSize(1000,585);e->addToDesktop(0);e->setVisible(true);
        e->toFront(true);pump(35);
        juce::Slider* dial=nullptr;
        for(auto* c:e->getChildren())if(c->getComponentID()=="band-gain-dial")dial=dynamic_cast<juce::Slider*>(c);
        if(!dial)return fail(__LINE__);
        juce::Label* readout=nullptr;
        for(auto* c:dial->getChildren())if(auto* l=dynamic_cast<juce::Label*>(c))readout=l;
        if(!readout)return fail(__LINE__);
        dial->showTextBox();pump(35);
        if(!readout->isBeingEdited())return fail(__LINE__);
        if(neighbor.isCurrentlyBlockedByAnotherModalComponent())return fail(__LINE__);
        if(i%2==0){
            neighbor.toFront(true);neighbor.grabKeyboardFocus();pump(35);
            if(neighbor.isCurrentlyBlockedByAnotherModalComponent())return fail(__LINE__);
            e->setVisible(false);pump(30);e->setVisible(true);pump(30);
        }
        // On odd iterations close with direct entry still open, and dispatch
        // all pending callbacks AFTER the editor has already been destroyed.
        e.reset();pump(50);
        if(neighbor.isCurrentlyBlockedByAnotherModalComponent())return fail(__LINE__);
    }
    // Hide midway through live CRT animation. The host lifecycle may
    // settle the display but must not touch the independent audio bypass.
    for(int phase=0;phase<2;++phase){
        if(!set("surgery_bypass",phase==0?0.f:1.f))return fail(__LINE__);
        e.reset(p->createEditor());e->setSize(1000,585);e->addToDesktop(0);e->setVisible(true);
        pump(phase==0?2100:40);
        if(!click("GRAPH POWER"))return fail(__LINE__);pump(40);
        BandsGraph* graph=nullptr;for(auto* child:e->getChildren())if(auto* g=dynamic_cast<BandsGraph*>(child))graph=g;
        if(!graph)return fail(__LINE__);
        const float bypass=p->apvts.getRawParameterValue("surgery_bypass")->load();
        e->setVisible(false);pump(30);
        if(graph->bootProgressForDiagnostics()>=0.||
           graph->screenVisibilityForDiagnostics()!=(bypass<.5f?1.:0.))return fail(__LINE__);
        e->removeFromDesktop();e.reset();pump(60);
        if(p->apvts.getRawParameterValue("surgery_bypass")->load()!=bypass)return fail(__LINE__);
    }
    neighbor.removeFromDesktop();
    log<<"PASS native peer coexistence, active-entry destruction, hide/show and deferred callbacks\n";
    std::cout<<"PASS OMNIS native presentation, POWER bypass, immediate native attachments, CRT, 100 mode requests, 20 lifecycles\n";return true;
}

