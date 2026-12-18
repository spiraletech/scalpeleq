#pragma once
#include "../Source/RootsEditor.h"
#include "../Source/ScalpelReferenceLayout.h"
#include <fstream>
inline bool verifySonarRecovery(){
    auto processor=std::make_unique<PRISMVSTAudioProcessor>();processor->prepareToPlay(48000,512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());editor->setSize(1120,755);
    BandsGraph* graph=nullptr;for(auto* child:editor->getChildren())if(auto* g=dynamic_cast<BandsGraph*>(child))graph=g;
    if(!graph)return false;
    auto set=[&](const char* id,float value){auto* p=processor->apvts.getParameter(id);p->setValueNotifyingHost(p->convertTo0to1(value));};
    auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    auto save=[](const juce::Image& image,const juce::String& name){juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile(name));out.setPosition(0);out.truncate();return juce::PNGImageFormat().writeImageToStream(image,out);};
    auto mode=[&](const char* text){for(auto* child:editor->getChildren())if(auto* b=dynamic_cast<juce::TextButton*>(child))if(b->getButtonText()==text){b->onClick();return true;}return false;};
    set("aura_memory",.05f);set("aura_color",1);
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File::getCurrentWorkingDirectory().getChildFile("surgery-test-music.ogg")));
    if(!reader||reader->lengthInSamples<100)return false;
    juce::AudioBuffer<float> music(2,(int)reader->lengthInSamples);reader->read(&music,0,music.getNumSamples(),0,true,true);
    juce::AudioBuffer<float> block(2,512);juce::MidiBuffer midi;juce::Random random(1015);double pink=0,pink2=0,pink3=0;long long position=0;
    auto feed=[&](int signal,float amplitude,int blocks){
        for(int n=0;n<blocks;++n){
            for(int i=0;i<512;++i,++position){
                const double t=position/48000.0;double v=0;
                if(signal==1||signal==4)v=amplitude*std::sin(juce::MathConstants<double>::twoPi*(signal==1?1000:4000)*t);
                if(signal==2){double white=random.nextFloat()*2-1;pink=.99765*pink+white*.099046;pink2=.963*pink2+white*.296516;pink3=.57*pink3+white*1.05269;v=(pink+pink2+pink3+white*.1848)*amplitude*.22;}
                for(int ch=0;ch<2;++ch){
                    double sample=v;
                    if(signal==3){const double source=position*reader->sampleRate/48000.0;const int a=(int)std::fmod(source,music.getNumSamples());const int b=(a+1)%music.getNumSamples();const double u=source-std::floor(source);sample=amplitude*((1-u)*music.getSample(ch,a)+u*music.getSample(ch,b));}
                    block.setSample(ch,i,(float)sample);
                }
            }
            processor->processBlock(block,midi);
            for(int ch=0;ch<2;++ch)for(int i=0;i<512;++i)if(!std::isfinite(block.getSample(ch,i)))return false;
            if(n%4==3)pump(12);
        }
        pump(60);return true;
    };
    editor->addToDesktop(0);editor->setTopLeftPosition(30,30);editor->setVisible(true);
    // A fast runner can reach the pixel assertions during GENESIS, when
    // the real renderer intentionally hides all magnets. Wait for the
    // actual screen state, not an assumed duration or a forced test state.
    const auto bootDeadline=juce::Time::getMillisecondCounterHiRes()+8000.;
    do {
        pump(25);
        if(graph->bootProgressForDiagnostics()<0.&&graph->screenVisibilityForDiagnostics()>=1.)break;
    }while(juce::Time::getMillisecondCounterHiRes()<bootDeadline);
    if(graph->bootProgressForDiagnostics()>=0.||graph->screenVisibilityForDiagnostics()<1.){
        std::cerr<<"Recovery: screen failed to reach online state; boot="
                 <<graph->bootProgressForDiagnostics()<<" visibility="<<graph->screenVisibilityForDiagnostics()<<'\n';
        save(graph->createComponentSnapshot(graph->getLocalBounds()),"surgery-ui-recovery-boot-failure.png");
        return false;
    }
    std::cout<<"RECOVERY: native GENESIS boot completed before pigment measurement\n";
    std::ofstream evidence("surgery-sonar-recovery.csv");evidence<<"signal,tab,peak_hz,peak_db,heat_pixels_ge5,mean_contrast\n";
    std::ofstream refresh("surgery-sonar-live-refresh.csv");refresh<<"signal,native_paints,elapsed_ms,paint_callbacks_per_second\n";
    std::ofstream floorReport("surgery-sonar-floor-contact.csv");
    floorReport<<"signal,tab,eligible_columns,anchored_columns,contact_ratio\n";
    // Shared graph regression: capture the actual color at a non-selected
    // band's magnet across native shelf transitions, then exercise native
    // mouse selection through ANALYZE. No new public test-only graph API.
    {
        const auto model=processor->magneticBandModel();
        // Native model + rendered hit target: all six seams stay fused after
        // lifecycle edits, and either logical end can drag the shared seam.
        {
            using namespace scalpel::bands;
            auto recovered=model;
            recovered.remove(2);
            if(!recovered.restore(2)||!recovered.setDomain(2,Domain::mid)
               ||!recovered.setDomain(2,Domain::stereo))return false;
            processor->setMagneticBandModel(recovered);pump(60);
            auto live=processor->magneticBandModel();
            for(int i=0;i<count-1;++i)
                if(live.link(i,Anchor::right).band!=i+1
                   ||live.link(i+1,Anchor::left).band!=i
                   ||graph->magnetDisplayPoint(2*i+1)!=graph->magnetDisplayPoint(2*i+2))return false;
            if(!live.moveMagnet(1,Anchor::right,132.))return false;
            processor->setMagneticBandModel(live);pump(60);
            live=processor->magneticBandModel();
            if(live.bands[1].right!=live.bands[2].left||std::abs(live.bands[2].left-132.)>.02
               ||!live.moveMagnet(2,Anchor::left,108.))return false;
            processor->setMagneticBandModel(live);pump(60);
            live=processor->magneticBandModel();
            if(live.bands[1].right!=live.bands[2].left||std::abs(live.bands[1].right-108.)>.02)return false;
            auto detached=model;
            if(!detached.releaseMagnet(4,Anchor::right))return false;
            processor->setMagneticBandModel(detached);pump(60);
            if(graph->magnetDisplayPoint(9)==graph->magnetDisplayPoint(10))return false;
            if(!graph->setBandDomainFromMenu(4,1))return false;
            auto unlinked=processor->magneticBandModel();
            if(!unlinked.isReleased(4,Anchor::right)||unlinked.link(4,Anchor::right).band>=0)return false;
            if(!unlinked.moveMagnet(4,Anchor::right,1800.))return false;
            processor->setMagneticBandModel(unlinked);pump(60);
            unlinked=processor->magneticBandModel();
            if(unlinked.isReleased(4,Anchor::right)||unlinked.bands[5].left!=2000.)return false;
            if(!unlinked.moveMagnet(4,Anchor::right,2100.))return false;
            processor->setMagneticBandModel(unlinked);pump(60);
            if(graph->magnetDisplayPoint(9)!=graph->magnetDisplayPoint(10))return false;
            processor->setMagneticBandModel(model);pump(60);
            std::cout<<"MAGNET SEAM RECOVERY: all six native hit targets, BAND 2/3 bidirectional drag PASS\\n";
        }
        const auto plot=scalpel::reference::plotLocal();
        const int bandOrdinal=2;
        if(!model.bands[(size_t)bandOrdinal].present)return false;
        const auto point=graph->magnetDisplayPoint(bandOrdinal*2);
        const auto target=juce::Colour(0xff000000u|(unsigned)juce::roundToInt(
            processor->apvts.getRawParameterValue("surgery_root3_rgb")->load()));
        graph->selectNode(0);graph->setFrozen(true);
        std::ofstream shared("surgery-shared-graph.csv");shared<<"tab,magnet_palette_pixels\n";
        for(const char* tab:{"BAND MODE","CARVE","ANALYZE"}){
            if(!mode(tab))return false;pump(220);
            const auto image=graph->createComponentSnapshot(graph->getLocalBounds());
            int palettePixels=0;
            for(int dy=-4;dy<=4;++dy)for(int dx=-4;dx<=4;++dx){
                const auto c=image.getPixelAt(juce::roundToInt(point.x)+dx,juce::roundToInt(point.y)+dy);
                const int difference=std::max({std::abs(c.getRed()-target.getRed()),std::abs(c.getGreen()-target.getGreen()),std::abs(c.getBlue()-target.getBlue())});
                if(difference<=12)++palettePixels;
            }
            shared<<tab<<','<<palettePixels<<'\n';
            if(!save(image,"surgery-ui-shared-graph-"+juce::String(tab)+".png"))return false;
            if(palettePixels<8){
                std::cerr<<"Recovery: missing band magnet pigment in "<<tab
                         <<"; pixels="<<palettePixels<<" boot="<<graph->bootProgressForDiagnostics()
                         <<" visibility="<<graph->screenVisibilityForDiagnostics()
                         <<" point="<<point.x<<','<<point.y
                         <<" target="<<target.toDisplayString(false)<<'\n';
                return false;
            }
        }
        const auto now=juce::Time::getCurrentTime();
        const auto event=[&](int flags){return juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(),point,juce::ModifierKeys(flags),
            1.f,0,0,0,0,graph,graph,now,point,now,1,false);};
        graph->mouseMove(event(0));
        if(graph->getMouseCursor()!=juce::MouseCursor(juce::MouseCursor::DraggingHandCursor))return false;
        const auto gridPoint=juce::Point<float>(plot.getCentreX(),plot.getY()+25.f);
        const auto gridEvent=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),gridPoint,juce::ModifierKeys(0),
            1.f,0,0,0,0,graph,graph,now,gridPoint,now,1,false);
        graph->mouseMove(gridEvent);
        if(graph->getMouseCursor()!=juce::MouseCursor(juce::MouseCursor::CrosshairCursor))return false;
        graph->mouseExit(gridEvent);
        if(graph->getMouseCursor()!=juce::MouseCursor(juce::MouseCursor::NormalCursor))return false;
        graph->mouseDown(event(juce::ModifierKeys::leftButtonModifier));graph->mouseUp(event(0));
        // A linked seam may select either adjacent band; it must not leave
        // the original, distant band selected.
        if(graph->selectedNode()/2==0){std::cerr<<"Recovery: ANALYZE magnet click ignored\n";return false;}
        // R17.4: render the real mouse gesture, not just a model edit.
        // A frozen frame isolates the obsolete pointer guide from FFT motion.
        {
            using namespace scalpel::bands;
            graph->selectNode(4);
            const auto origin=graph->magnetDisplayPoint(4);
            const auto destination=origin.translated(30.f,0.f);
            const auto dragEvent=[&](juce::Point<float> p,int flags,bool dragged){
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                    p,juce::ModifierKeys(flags),1.f,0,0,0,0,graph,graph,now,origin,now,1,dragged);
            };
            const auto capture=[&](){
                juce::Image frame(juce::Image::ARGB,graph->getWidth(),graph->getHeight(),true,juce::SoftwareImageType{});
                juce::Graphics g(frame);graph->paint(g);return frame;
            };
            const auto sameOldGuide=[&](const juce::Image& a,const juce::Image& b){
                const int x=juce::roundToInt(origin.x);
                for(int y=juce::roundToInt(plot.getY())+35;y<juce::roundToInt(plot.getCentreY())-30;++y)
                    for(int dx=-1;dx<=1;++dx)
                        if(a.getPixelAt(x+dx,y)!=b.getPixelAt(x+dx,y))return false;
                return true;
            };
            graph->mouseMove(dragEvent(origin,0,false));
            graph->mouseDown(dragEvent(origin,juce::ModifierKeys::leftButtonModifier,false));
            graph->mouseDrag(dragEvent(destination,juce::ModifierKeys::leftButtonModifier,true));
            const auto movedModel=processor->magneticBandModel();
            if(!movedModel.valid()||movedModel.bands[2].left==model.bands[2].left){
                std::cerr<<"R17.4 drag fixture did not move the shared seam\n";return false;
            }
            const auto during=capture();
            graph->mouseExit(dragEvent(destination,0,true));
            const auto duringWithoutHover=capture();
            if(!sameOldGuide(during,duringWithoutHover)){
                std::cerr<<"R17.4 stale gray hover guide during magnet drag\n";return false;
            }
            // Re-establish captured pointer state before release so the
            // after-release frame tests the normal gesture lifecycle.
            graph->mouseDrag(dragEvent(destination,juce::ModifierKeys::leftButtonModifier,true));
            graph->mouseUp(dragEvent(destination,0,true));
            const auto released=capture();
            graph->mouseExit(dragEvent(destination,0,true));
            const auto releasedWithoutHover=capture();
            if(!sameOldGuide(released,releasedWithoutHover)){
                std::cerr<<"R17.4 stale gray hover guide after magnet release\n";return false;
            }
            if(!save(during,"surgery-ui-magnet-drag-no-ghost.png")
                ||!save(released,"surgery-ui-magnet-release-no-ghost.png"))return false;
            processor->setMagneticBandModel(model);pump(60);
            std::cout<<"R17.4 MAGNET HOVER: no stale origin guide during or after drag PASS\n";
        }
        // A muted territory follows both boundaries, even while frozen,
        // in each shelf and while another band is selected.
        graph->selectNode(0);
        const auto muteId=PRISMVSTAudioProcessor::bandMuteId(bandOrdinal);
        auto* muteParam=processor->apvts.getParameter(muteId);
        if(!muteParam){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        const auto floorY=juce::roundToInt(plot.getBottom()-2.f);
        const auto floorPigment=target.brighter(.65f);
        const auto xFor=[&](double f){return plot.getX()+plot.getWidth()*(float)prism::bands::visual::graphUnit((float)f);};
        auto checkFloor=[&](const scalpel::bands::Model& layout,const char* tab,const char* phase){
            const auto image=graph->createComponentSnapshot(graph->getLocalBounds());
            const auto& b=layout.bands[(size_t)bandOrdinal];
            const int lo=juce::roundToInt(xFor(b.left))+3,hi=juce::roundToInt(xFor(b.right))-3;
            int matched=0;
            for(int x=lo;x<=hi;++x){
                const auto c=image.getPixelAt(x,floorY);
                const int diff=std::max({std::abs(c.getRed()-floorPigment.getRed()),std::abs(c.getGreen()-floorPigment.getGreen()),std::abs(c.getBlue()-floorPigment.getBlue())});
                matched+=diff<=18;
            }
            const bool saved=save(image,"surgery-ui-mute-target-"+juce::String(tab)+"-"+phase+".png");
            if(!saved||hi<=lo||matched<.8f*(hi-lo+1))
                std::cerr<<"Recovery: MUTE floor "<<tab<<' '<<phase<<" matched="<<matched<<" expected="<<(hi-lo+1)<<" saved="<<saved<<'\n';
            return saved&&hi>lo&&matched>=.8f*(hi-lo+1);
        };
        muteParam->setValueNotifyingHost(1.f);
        auto moved=model;
        const auto& band=model.bands[(size_t)bandOrdinal];
        if(!moved.moveSeam(bandOrdinal,scalpel::bands::Anchor::left,band.left*1.12)
            ||!moved.moveSeam(bandOrdinal,scalpel::bands::Anchor::right,band.right*.90)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        for(const char* tab:{"BAND MODE","CARVE","ANALYZE"}){
            if(!mode(tab)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            processor->setMagneticBandModel(model);pump(220);
            if(!checkFloor(model,tab,"original")){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            processor->setMagneticBandModel(moved);pump(60);
            if(!checkFloor(moved,tab,"moved")){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        }
        processor->setMagneticBandModel(model);
        muteParam->setValueNotifyingHost(0.f);
        // Native graph union while frozen, independent of focused band.
        auto solo=[&](int bandOrdinal,bool on){auto* p=processor->apvts.getParameter(PRISMVSTAudioProcessor::bandTerritorySoloId(bandOrdinal));p->setValueNotifyingHost(on?1.f:0.f);};
        // SOLO is a true audition view. Exercise a fixed frozen broadband
        // fixture so hidden non-solo spectrum is distinguishable from silence.
        std::array<float,PRISMVSTAudioProcessor::labBars> fixture{},fixturePeaks{};
        fixture.fill(-18.f);fixturePeaks.fill(-12.f);
        graph->setFrozen(false);graph->updateAnalyzer(fixture,fixturePeaks);graph->setFrozen(true);
        const auto samplePoint=[&](int band){const auto& b=model.bands[(size_t)band];return juce::Point<int>{juce::roundToInt(xFor(std::sqrt(b.left*b.right))),juce::roundToInt(plot.getCentreY())};};
        const auto checkRegions=[&](unsigned mask){
            const auto regions=graph->soloSpectrumRegions(model,mask);
            for(int band=0;band<7;++band)
                if(regions.containsPoint(samplePoint(band))!=(mask==0||bool(mask&(1u<<band)))){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            return true;
        };
        for(const char* tab:{"BAND MODE","CARVE","ANALYZE"}){
            if(!mode(tab)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}pump(220);
            if(!checkRegions(0)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            const auto before=graph->createComponentSnapshot(graph->getLocalBounds());
            solo(1,true);solo(4,true);pump(60);
            auto image=graph->createComponentSnapshot(graph->getLocalBounds());
            if(!checkRegions((1u<<1)|(1u<<4))){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            // Compare an interior spectral pixel away from label, rail,
            // handle, response and guide lines. Excluded bands must change.
            int changedOutside=0;
            const auto p=samplePoint(3);
            for(int y=juce::roundToInt(plot.getCentreY())+22;y<juce::roundToInt(plot.getBottom())-8;++y)
                for(int x=p.x-5;x<=p.x+5;++x)
                    changedOutside+=before.getPixelAt(x,y)!=image.getPixelAt(x,y);
            if(changedOutside<20){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            if(!save(image,"surgery-ui-solo-union-"+juce::String(tab)+".png")){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            solo(1,false);pump(40);
            if(!checkRegions(1u<<4)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            solo(4,false);pump(40);
            if(!checkRegions(0)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        }
        graph->setFrozen(false);
        if(!mode("BAND MODE")){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        // Exercise the exact domain command used by the asynchronous
        // popup callback, including state recall and independent master.
        for(int bandOrdinal=0;bandOrdinal<7;++bandOrdinal)for(int domain:{1,2,0}){
            if(!graph->setBandDomainFromMenu(bandOrdinal,domain)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            pump(25);
            const auto routed=processor->magneticBandModel();
            for(int j=0;j<7;++j){
                const auto& a=routed.bands[(size_t)j];const auto& b=model.bands[(size_t)j];
                if(a.left!=b.left||a.right!=b.right||a.present!=b.present||
                    (int)a.domain!=(j==bandOrdinal?domain:0)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            }
            for(int seam=0;seam<6;++seam){
                using scalpel::bands::Anchor;
                if(routed.link(seam,Anchor::right).band!=seam+1||routed.link(seam+1,Anchor::left).band!=seam
                   ||graph->magnetDisplayPoint(2*seam+1)!=graph->magnetDisplayPoint(2*seam+2)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            }
            if(processor->getMasterDomain()!=0){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        }
        if(!graph->setBandDomainFromMenu(4,2)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        graph->selectNode(8);pump(40);
        solo(1,true);solo(4,true);
        if(!feed(1,.12f,48)||processor->getAnalyzerDomain()!=0){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        set("master_output_domain",1.f);
        if(!feed(1,.12f,48)||processor->getAnalyzerDomain()!=1){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        set("master_output_domain",0.f);
        juce::MemoryBlock state;processor->getStateInformation(state);
        auto restored=std::make_unique<PRISMVSTAudioProcessor>();
        restored->setStateInformation(state.getData(),(int)state.getSize());
        if((int)restored->magneticBandModel().bands[4].domain!=2||
           restored->getMasterDomain()!=0||restored->getBandSoloMask()!=((1u<<1)|(1u<<4))){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        const auto recalled=restored->magneticBandModel();
        for(int seam=0;seam<6;++seam)
            if(recalled.link(seam,scalpel::bands::Anchor::right).band!=seam+1
               ||recalled.link(seam+1,scalpel::bands::Anchor::left).band!=seam){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        solo(1,false);solo(4,false);
        if(!graph->setBandDomainFromMenu(4,0)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        graph->selectNode(0);pump(40);
    }
    // Button hover must never produce a tooltip. Check every native
    // button, including hidden shelf controls, across all three modes.
    const auto noButtonTooltips=[](auto&& self,juce::Component& parent)->bool{
        if(auto* button=dynamic_cast<juce::Button*>(&parent)){
            if(button->getTooltip().isNotEmpty()){
                std::cerr<<"Recovery: button tooltip drift: "<<button->getButtonText()<<'\n';
                {std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
            }
        }
        for(auto* child:parent.getChildren())if(!self(self,*child)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
        return true;
    };
    for(const char* tab:{"BAND MODE","CARVE","ANALYZE"}){
        if(!mode(tab)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}pump(25);
        if(!noButtonTooltips(noButtonTooltips,*editor)){std::cerr<<"Recovery assertion at "<<__LINE__<<'\n';return false;}
    }
    if(!mode("BAND MODE"))return false;
    float firstPeak=0;
    for(int signal:{1,2,3,4}){
        graph->setFrozen(false);const auto liveStart=std::chrono::steady_clock::now();const auto paintsBefore=graph->paintedFrames();if(!feed(signal,signal==3?.8f:.3f,64))return false;
        if(graph->paintedFrames()<=paintsBefore+2){std::cerr<<"Recovery: native window did not animate\n";return false;}
        const double liveMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-liveStart).count();
        refresh<<signal<<','<<graph->paintedFrames()-paintsBefore<<','<<liveMs<<','<<(graph->paintedFrames()-paintsBefore)*1000/liveMs<<'\n';
        const auto metrics=graph->spectralMetrics();
        if(!metrics.signalPresent||metrics.loudestDb<=-85){std::cerr<<"Recovery: live pipeline lacks signal "<<signal<<"\n";return false;}
        if(signal==1){firstPeak=metrics.loudestHz;if(std::abs(firstPeak-1000)>120)return false;}
        if(signal==4&&std::abs(metrics.loudestHz-4000)>400)return false;
        for(const char* tab:{"BAND MODE","CARVE","ANALYZE"}){
            if(!mode(tab))return false;pump(25);graph->setFrozen(true);
            set("aura_color",1);auto on=graph->createComponentSnapshot(graph->getLocalBounds());
            set("aura_color",0);auto off=graph->createComponentSnapshot(graph->getLocalBounds());
            int visible=0;double contrast=0;int count=0;
            for(int y=70;y<graph->getHeight()-60;++y)for(int x=65;x<graph->getWidth()-65;++x){
                auto a=on.getPixelAt(x,y),b=off.getPixelAt(x,y);
                const int difference=std::max({std::abs(a.getRed()-b.getRed()),std::abs(a.getGreen()-b.getGreen()),std::abs(a.getBlue()-b.getBlue())});
                if(difference>=5)++visible;contrast+=difference;++count;
            }
            evidence<<signal<<','<<tab<<','<<metrics.loudestHz<<','<<metrics.loudestDb<<','<<visible<<','<<contrast/count<<'\n';
            if((signal==2&&(visible<10000||contrast/count<2))||visible<80){
                const auto prefix="surgery-ui-recovery-failure-"+juce::String(signal)+"-"+tab;
                save(on,prefix+"-heat-on.png");save(off,prefix+"-heat-off.png");
                std::cerr<<"Recovery: "<<(visible<80?"no visible heat":"pink-noise heat is invisible")
                    <<" for "<<signal<<' '<<tab<<"; visible="<<visible<<", contrast="<<contrast/count<<'\n';
                return false;
            }
            // Captain FLOOR LOCK: inspect the actual frozen native graph pixels,
            // not the mesh vertex coordinates. Thermal on/off differencing
            // rejects static grid and background. Strong interior columns must
            // remain visibly connected to within two pixels of the graph floor.
            if(juce::String(tab)=="ANALYZE"&&(signal==1||signal==2)){
                const auto plot=scalpel::reference::plotLocal().toNearestInt();
                const auto delta=[&](int x,int y){
                    const auto a=on.getPixelAt(x,y),b=off.getPixelAt(x,y);
                    return std::max({std::abs(a.getRed()-b.getRed()),std::abs(a.getGreen()-b.getGreen()),std::abs(a.getBlue()-b.getBlue())});
                };
                int eligible=0,anchored=0;
                for(int x=plot.getX()+4;x<plot.getRight()-4;++x){
                    int inner=0;
                    for(int y=plot.getBottom()-16;y<=plot.getBottom()-10;++y)inner=std::max(inner,delta(x,y));
                    if(inner<12)continue;
                    ++eligible;
                    if(delta(x,plot.getBottom()-4)>=5&&delta(x,plot.getBottom()-2)>=5)++anchored;
                }
                const float ratio=eligible>0?(float)anchored/eligible:0.f;
                floorReport<<signal<<','<<tab<<','<<eligible<<','<<anchored<<','<<ratio<<'\n';
                if(eligible<(signal==1?8:100)||ratio<.80f){
                    save(on,"surgery-ui-floor-failure-"+juce::String(signal)+"-heat-on.png");
                    save(off,"surgery-ui-floor-failure-"+juce::String(signal)+"-heat-off.png");
                    std::cerr<<"Recovery: floor contact "<<ratio<<" ("<<anchored<<"/"<<eligible<<") for signal "<<signal<<'\n';
                    return false;
                }
                if(!save(on,"surgery-ui-floor-locked-"+juce::String(signal)+".png"))return false;
            }
            set("aura_color",1);graph->setFrozen(false);pump(25);
            if(!save(editor->createComponentSnapshot(editor->getLocalBounds()),"surgery-ui-recovery-signal"+juce::String(signal)+"-"+tab+".png"))return false;
        }
        // Selecting another BAND changes presentation but never FFT buffers.
        std::array<float,PRISMVSTAudioProcessor::labBars> before{},pk{},after{},ap{};
        processor->copyPrismLabBars(before,pk);graph->selectNode(8);processor->copyPrismLabBars(after,ap);
        if(before!=after||pk!=ap)return false;graph->selectNode(0);
    }
    // WP09D.16: a common, measured broadband contour for all legal X-RAY
    // companions. Seed the fluid before freezing, capture LIQUID first
    // because disabling it clears its internal field. No input between images.
    if(!mode("ANALYZE"))return false;
    graph->setFrozen(false);
    set("scalpel_xray",1);set("black_blood_optics",0);
    set("aura_color",0);set("black_blood_enabled",1);
    set("analyze_display_range",60);set("analyze_trace_morph",0);
    pump(60);if(!feed(2,.3f,80))return false;
    graph->setFrozen(true);
    const auto common=graph->spectralMetrics();
    if(!common.signalPresent)return false;
    std::ofstream opticalComparison("surgery-xray-frozen-comparison.csv");
    opticalComparison<<"companion,peak_hz,peak_db,mean_rgb_delta_vs_phantom,changed_pixels_ge5\n";
    struct Specimen {const char* name;float optical,liquid,heat;};
    const Specimen specimens[]={{"LIQUID",0,1,0},{"PHANTOM",0,0,0},{"FUSION",1,0,0},{"MATRIX",3,0,0},{"HEATMAP",0,0,1},{"PHANTOM-REPEAT",0,0,0}};
    std::array<juce::Image,6> captures;
    for(size_t i=0;i<captures.size();++i){
        const auto& s=specimens[i];
        set("black_blood_optics",s.optical);set("black_blood_enabled",s.liquid);set("aura_color",s.heat);
        pump(50);
        const auto measured=graph->spectralMetrics();
        if(!graph->isFrozen()||measured.loudestHz!=common.loudestHz||measured.loudestDb!=common.loudestDb){
            std::cerr<<"Recovery: frozen comparison measurement drift "<<s.name<<'\n';return false;
        }
        captures[i]=graph->createComponentSnapshot(graph->getLocalBounds());
        if(!captures[i].isValid()||!save(captures[i],"surgery-ui-XRAY-FROZEN-"+juce::String(s.name)+".png"))return false;
    }
    const auto plot=scalpel::reference::plotLocal().toNearestInt().getIntersection(captures[1].getBounds()).reduced(3);
    for(size_t i=0;i<captures.size();++i){
        double sum=0;int changed=0,count=0;
        for(int y=plot.getY();y<plot.getBottom();++y)for(int x=plot.getX();x<plot.getRight();++x){
            const auto a=captures[i].getPixelAt(x,y),b=captures[1].getPixelAt(x,y);
            const int dr=std::abs(a.getRed()-b.getRed()),dg=std::abs(a.getGreen()-b.getGreen()),db=std::abs(a.getBlue()-b.getBlue());
            sum+=(dr+dg+db)/3.;changed+=std::max({dr,dg,db})>=5;++count;
        }
        opticalComparison<<specimens[i].name<<','<<common.loudestHz<<','<<common.loudestDb<<','<<sum/std::max(1,count)<<','<<changed<<'\n';
    }
    // Isolate the dimensional switch with identical frozen measurements
    // and the same neutral companion; capture 2D versus 3D without a
    // new FFT frame, gain change, or companion switch.
    set("scalpel_xray",0);pump(50);
    const auto planar=graph->createComponentSnapshot(graph->getLocalBounds());
    set("scalpel_xray",1);pump(50);
    const auto dimensional=graph->createComponentSnapshot(graph->getLocalBounds());
    if(!planar.isValid()||!dimensional.isValid()
       ||graph->spectralMetrics().loudestHz!=common.loudestHz
       ||graph->spectralMetrics().loudestDb!=common.loudestDb
       ||!save(planar,"surgery-ui-XRAY-ISOLATED-OFF.png")
       ||!save(dimensional,"surgery-ui-XRAY-ISOLATED-ON.png"))return false;
    // Same frozen frame, CLOUD as the primary material, with the
    // independent X-RAY control OFF and ON. Neither changes measurement.
    set("scalpel_xray",0);set("black_blood_enabled",1);pump(50);
    const auto cloud=graph->createComponentSnapshot(graph->getLocalBounds());
    set("scalpel_xray",1);pump(50);
    const auto cloudXray=graph->createComponentSnapshot(graph->getLocalBounds());
    if(!cloud.isValid()||!cloudXray.isValid()
       ||graph->spectralMetrics().loudestHz!=common.loudestHz
       ||graph->spectralMetrics().loudestDb!=common.loudestDb
       ||!save(cloud,"surgery-ui-CLOUD-LAB109-OFF.png")
       ||!save(cloudXray,"surgery-ui-CLOUD-LAB109-XRAY.png"))return false;
    set("black_blood_enabled",0);pump(50);
    // Record every primary form without X-RAY on the same frozen signal.
    // Stable parameter ordinals are deliberately retained.
    set("scalpel_xray",0);
    const Specimen family[]={{"CLOUD",0,1,0},{"REACTIVE",1,0,0},{"PHANTOM",0,0,0},{"BASIC",3,0,0},{"HEAT-MAP",0,0,1}};
    for(const auto& s:family){
        set("black_blood_optics",s.optical);set("black_blood_enabled",s.liquid);set("aura_color",s.heat);pump(50);
        auto image=graph->createComponentSnapshot(graph->getLocalBounds());
        if(!image.isValid()||!save(image,"surgery-ui-FAMILY-"+juce::String(s.name)+".png")
           ||graph->spectralMetrics().loudestHz!=common.loudestHz
           ||graph->spectralMetrics().loudestDb!=common.loudestDb)return false;
    }
    // Explicit PHANTOM R04 native A/B captures on the same frozen input.
    set("aura_color",0);set("black_blood_enabled",0);set("black_blood_optics",0);pump(50);
    const auto phantomPlanar=graph->createComponentSnapshot(graph->getLocalBounds());
    set("scalpel_xray",1);pump(50);
    const auto phantomDepth=graph->createComponentSnapshot(graph->getLocalBounds());
    if(!phantomPlanar.isValid()||!phantomDepth.isValid()
       ||!save(phantomPlanar,"surgery-ui-PHANTOM-R04-OFF.png")
       ||!save(phantomDepth,"surgery-ui-PHANTOM-R04-XRAY.png")
       ||graph->spectralMetrics().loudestHz!=common.loudestHz
       ||graph->spectralMetrics().loudestDb!=common.loudestDb)return false;
    set("scalpel_xray",0);pump(50);
    // Compare BASIC with TRACE OFF/ON on the identical frozen input.
    set("aura_color",0);set("black_blood_enabled",0);set("black_blood_optics",3);pump(50);
    const auto icePlanar=graph->createComponentSnapshot(graph->getLocalBounds());
    set("scalpel_xray",1);pump(50);
    const auto iceDepth=graph->createComponentSnapshot(graph->getLocalBounds());
    if(!icePlanar.isValid()||!iceDepth.isValid()
       ||!save(icePlanar,"surgery-ui-BASIC-OFF.png")
       ||!save(iceDepth,"surgery-ui-BASIC-XRAY.png")
       ||graph->spectralMetrics().loudestHz!=common.loudestHz
       ||graph->spectralMetrics().loudestDb!=common.loudestDb)return false;
    // Record HEAT MAP and REACTIVE with X-RAY on, same frozen signal.
    // Existing family capture set already covers the planar forms.
    set("black_blood_optics",0);set("aura_color",1);pump(50);
    const auto thermalDepth=graph->createComponentSnapshot(graph->getLocalBounds());
    set("aura_color",0);set("black_blood_optics",1);pump(50);
    const auto reactiveDepth=graph->createComponentSnapshot(graph->getLocalBounds());
    if(!thermalDepth.isValid()||!reactiveDepth.isValid()
       ||!save(thermalDepth,"surgery-ui-HEATMAP-R02-XRAY.png")
       ||!save(reactiveDepth,"surgery-ui-REACTIVE-R02-XRAY.png")
       ||graph->spectralMetrics().loudestHz!=common.loudestHz
       ||graph->spectralMetrics().loudestDb!=common.loudestDb)return false;
    set("black_blood_optics",0);pump(50);
    // Evidence only: color-distance statistics are diagnostic, not an
    // acceptance claim. The floor and existing heat visibility gates remain.
    set("aura_color",1);pump(25);
    graph->setFrozen(false);if(!feed(4,.03f,80))return false;const float quiet=graph->spectralMetrics().loudestDb;
    if(!feed(4,.3f,40)||graph->spectralMetrics().loudestDb<quiet+12)return false;
    if(!feed(0,0,180))return false;graph->setFrozen(true);
    const auto silence=graph->spectralMetrics();if(silence.loudestDb>-115)return false;
    set("aura_color",1);auto silentOn=graph->createComponentSnapshot(graph->getLocalBounds());
    set("aura_color",0);auto silentOff=graph->createComponentSnapshot(graph->getLocalBounds());
    int silentDifference=0;for(int y=70;y<graph->getHeight()-60;++y)for(int x=65;x<graph->getWidth()-65;++x)
        if(silentOn.getPixelAt(x,y)!=silentOff.getPixelAt(x,y))++silentDifference;
    if(silentDifference>100){std::cerr<<"Recovery: fabricated silence heat "<<silentDifference<<'\n';return false;}
    if(!save(silentOn,"surgery-ui-recovery-silence.png"))return false;
    editor->removeFromDesktop();
    // Display controls are audio-null, even while animated/automated.
    auto reference=std::make_unique<PRISMVSTAudioProcessor>();auto visual=std::make_unique<PRISMVSTAudioProcessor>();
    reference->prepareToPlay(48000,512);visual->prepareToPlay(48000,512);juce::AudioBuffer<float> a(2,512),b(2,512);
    for(int n=0;n<80;++n){
        for(const auto* id:{"aura_color","aura_memory","analyzer_depth","analyzer_slope","analyze_trace_morph","analyze_display_range","black_blood_enabled","black_blood_optics","orca_resonance"}){
            auto* parameter=visual->apvts.getParameter(id);parameter->setValueNotifyingHost((n%17)/16.f);
        }
        for(int ch=0;ch<2;++ch)for(int i=0;i<512;++i){const float v=(random.nextFloat()*2-1)*.12f;a.setSample(ch,i,v);b.setSample(ch,i,v);}
        reference->processBlock(a,midi);visual->processBlock(b,midi);
        for(int ch=0;ch<2;++ch)for(int i=0;i<512;++i)if(a.getSample(ch,i)!=b.getSample(ch,i))return false;
    }
    std::cout<<"RECOVERY: live-before-audio editor, 1k/4k sine, pink noise, recorded singing, four tabs, silence, ROOT measurement invariance and bit-exact visualization/audio null passed\n";
    return true;
}
