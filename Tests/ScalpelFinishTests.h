#pragma once
#include "../Source/RootsEditor.h"
#include <iostream>
// ET-MOTION-016 supersedes the 1.0.8.6 atlas, red navigation, mismatched
// dial-ring and transparent-cap geometry contracts. Native processing and
// C01's complete regression remain independent gates, not waived here.
inline bool verifyScalpelFinish(){
    const auto fail=[](int line){std::cerr<<"OMNIS UI contract failed at "<<line<<'\n';return false;};
    auto p=std::make_unique<PRISMVSTAudioProcessor>();p->prepareToPlay(48000,512);
    std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor());
    const auto button=[&](const juce::String& name)->juce::Button*{for(auto* c:e->getChildren())if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getButtonText()==name&&b->isVisible())return b;return nullptr;};
    const auto choose=[&](const char* name){auto* b=button(name);if(!b||!b->onClick)return false;b->onClick();juce::Timer::callPendingTimersSynchronously();return true;};
    const auto snapshot=[&]{std::vector<float> values;for(auto* v:p->getParameters())values.push_back(v->getValue());return values;};
    const auto baseline=snapshot();
    for(const auto size:std::array<juce::Point<int>,3>{{{896,524},{1344,786},{1792,1048}}}){
        e->setSize(size.x,size.y);
        for(const auto* page:{"BAND MODE","CARVE","ANALYZE"}){
            if(!choose(page))return fail(__LINE__);
            int rotaries=0,selectedTabs=0;
            for(auto* c:e->getChildren()){
                if(auto* b=dynamic_cast<BandSelectorButton*>(c)){
                    const int index=scalpel::finish::bandKeyIndex(b->getButtonText());
                    if(index<0||b->getBounds()!=scalpel::reference::band(index))return fail(__LINE__);
                    const auto t=b->getTransform();const auto l=scalpel::omnis::Layout(size.x,size.y);
                    if(std::abs(t.mat00-l.scale*1280.f/1120.f)>.0001f)return fail(__LINE__);
                }
                if(auto* b=dynamic_cast<juce::Button*>(c);b&&scalpel::omnis::navigation(b->getButtonText())){
                    selectedTabs+=b->getToggleState();if(b->getWidth()!=405||b->getHeight()!=54||b->getY()!=477)return fail(__LINE__);
                }
                if(auto* s=dynamic_cast<juce::Slider*>(c);s&&s->isVisible()&&s->getComponentID()!="master-output-trim"){
                    ++rotaries;if(std::abs(s->getY()+scalpel::omnis::controls::localRotaryY-scalpel::omnis::controls::rotaryCentreY)>.001f||s->getWidth()!=168)return fail(__LINE__);
                    auto im=s->createComponentSnapshot(s->getLocalBounds());if(!im.isValid())return fail(__LINE__);
                }
                if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->isVisible()&&b->getY()>=538){
                    const bool power=b->getButtonText()=="ON"||b->getButtonText()=="OFF"||b->getButtonText()=="HEAT MAP"||b->getButtonText()=="FREEZE"||b->getButtonText()=="RESUME";
                    if(b->getButtonText()=="MUTE"){
                        if(juce::String(page)!="BAND MODE"||b->getWidth()!=143||b->getHeight()!=32||b->getY()!=542||std::abs(b->getBounds().toFloat().getCentreX()-135.f)>.51f)return fail(__LINE__);
                    }else if(b->getWidth()!=(power?143:154)||b->getHeight()!=(power?46:47))return fail(__LINE__);
                    const auto neutral=[&](const juce::Image& im,const char* phase){
                        if(!im.isValid())return false;
                        for(int y=0;y<im.getHeight();++y)for(int x=0;x<im.getWidth();++x){
                            auto col=im.getPixelAt(x,y);
                            if(col.getRed()>col.getGreen()+18||col.getGreen()>col.getRed()+18){
                                std::cerr<<"OMNIS chromatic pixel: "<<b->getButtonText().toStdString()
                                    <<" page="<<page<<" size="<<size.x<<"x"<<size.y<<" phase="<<phase
                                    <<" x="<<x<<" y="<<y<<" RGBA="<<(int)col.getRed()<<','
                                    <<(int)col.getGreen()<<','<<(int)col.getBlue()<<','<<(int)col.getAlpha()<<'\n';
                                return false;
                            }
                        }
                        return true;
                    };
                    if(!neutral(b->createComponentSnapshot(b->getLocalBounds()),"snapshot"))return fail(__LINE__);
                    // Retain the original tolerance; additionally exercise the actual
                    // renderer at five pressure levels in both press/release states.
                    if(dynamic_cast<OmnisClackButton*>(b)){
                        for(double pressure:{0.,.25,.5,.75,1.})for(bool down:{false,true}){
                            juce::Image frame(juce::Image::ARGB,b->getWidth(),b->getHeight(),true,juce::SoftwareImageType{});
                            juce::Graphics g(frame);
                            scalpel::omnis::oled(g,*b,false,down,pressure);
                            if(!neutral(frame,down?"press":"release")){
                                std::cerr<<"pressure="<<pressure<<'\n';return fail(__LINE__);
                            }
                        }
                    }
                }
            }
            if(button("MUTE")!=nullptr||((button("CLOUD")!=nullptr)!=(juce::String(page)=="ANALYZE")))return fail(__LINE__);
            // Approved ANALYZE convergence: three native dials, identical to CARVE.
            if(selectedTabs!=1||rotaries!=(juce::String(page)=="BAND MODE"?2:3))return fail(__LINE__);
            if(juce::String(page)=="ANALYZE"){
                const auto* liquid=button("CLOUD");const auto* phantom=button("PHANTOM");
                if(!liquid||!phantom||liquid->getBounds()!=scalpel::omnis::controls::function(0).toNearestInt()
                    ||phantom->getBounds()!=scalpel::omnis::controls::function(2).toNearestInt())return fail(__LINE__);
                const std::array<const char*,3> ids{"analyze-visual-decay","analyze-trace-morph","analyze-resonance"};
                const std::array<int,3> centers{340,568,796};
                for(size_t i=0;i<ids.size();++i){
                    juce::Slider* dial=nullptr;
                    for(auto* child:e->getChildren())if(child->getComponentID()==ids[i])dial=dynamic_cast<juce::Slider*>(child);
                    if(!dial||!dial->isVisible()||dial->getBounds()!=scalpel::omnis::controls::dial(centers[i]))return fail(__LINE__);
                    if(i==2&&(dial->getMinimum()!=0.0||dial->getMaximum()!=100.0||dial->getValue()!=0.0))return fail(__LINE__);
                }
            }
            if(e->getWidth()!=size.x||e->getHeight()!=size.y)return fail(__LINE__);
            if(!e->createComponentSnapshot(e->getLocalBounds()).isValid())return fail(__LINE__);
        }
    }
    if(snapshot()!=baseline)return fail(__LINE__);
    // WP09D.55B: the same native coordinates drive rendering and hit tests.
    BandsGraph* graph=nullptr;
    for(auto* c:e->getChildren())if(auto* candidate=dynamic_cast<BandsGraph*>(c))graph=candidate;
    if(!graph||!choose("BAND MODE"))return fail(__LINE__);
    const auto checkSpacing=[&]{
        const auto layout=p->magneticBandModel();
        using scalpel::bands::Anchor;
        for(int i=0;i<14;++i)for(int j=i+1;j<14;++j){
            if(!layout.bands[(size_t)(i/2)].present||!layout.bands[(size_t)(j/2)].present)continue;
            const auto neighbor=layout.touchingNeighbor(i/2,i%2?Anchor::right:Anchor::left);
            const bool shared=neighbor.band>=0&&neighbor.band*2+(neighbor.anchor==Anchor::right)==j;
            const float distance=graph->magnetDisplayPoint(i).getDistanceFrom(graph->magnetDisplayPoint(j));
            if(shared?distance>.01f:distance<19.9f)return false;
        }
        return true;
    };
    const auto original=p->magneticBandModel();
    if(!checkSpacing())return fail(__LINE__);
    int distinct=0;
    for(int i=0;i<14;++i){
        bool seen=false;
        for(int j=0;j<i;++j)seen|=graph->magnetDisplayPoint(i).getDistanceFrom(graph->magnetDisplayPoint(j))<.01f;
        if(!seen)++distinct;
    }
    if(distinct!=8)return fail(__LINE__);
    for(int band=0;band<6;++band)
        if(original.link(band,scalpel::bands::Anchor::right).band!=band+1
            ||original.link(band+1,scalpel::bands::Anchor::left).band!=band)return fail(__LINE__);
    for(int band=0;band<7;++band){
        for(int domain:{1,2,0}){
            if(!graph->setBandDomainFromMenu(band,domain)||!checkSpacing())return fail(__LINE__);
            const auto model=p->magneticBandModel();
            if(!model.valid()||(int)model.bands[(size_t)band].domain!=domain)return fail(__LINE__);
            for(int other=0;other<7;++other){
                if(model.bands[(size_t)other].left!=original.bands[(size_t)other].left
                    ||model.bands[(size_t)other].right!=original.bands[(size_t)other].right
                    ||(int)model.bands[(size_t)other].domain!=(other==band?domain:0))return fail(__LINE__);
            }
        }
    }
    auto connected=original;
    connected.unlink(1,scalpel::bands::Anchor::right);
    if(!connected.connect(1,scalpel::bands::Anchor::right,2,scalpel::bands::Anchor::left))return fail(__LINE__);
    p->setMagneticBandModel(connected);
    if(!checkSpacing()||p->magneticBandModel().link(1,scalpel::bands::Anchor::right).band!=2)return fail(__LINE__);
    p->setMagneticBandModel(original);
    graph->selectNode(4);
    const auto phaseId=PRISMVSTAudioProcessor::bandTerritoryControlId(2,"phase");
    const auto trackId=PRISMVSTAudioProcessor::bandTerritoryControlId(2,"decay");
    auto* phaseParam=p->apvts.getParameter(phaseId);
    auto* trackParam=p->apvts.getParameter(trackId);
    auto* trackButton=button("DECAY");
    if(!phaseParam||!trackParam||!trackButton||button("PHASE CORRECTION"))return fail(__LINE__);
    phaseParam->setValueNotifyingHost(1.f); // legacy automation is independent
    trackParam->setValueNotifyingHost(1.f);
    const auto pump=[](){juce::MessageManager::getInstance()->runDispatchLoopUntil(80);};
    pump();
    if(!trackButton->isEnabled()||!trackButton->getToggleState())return fail(__LINE__);
    for(int domain:{1,2,0}){
        if(!graph->setBandDomainFromMenu(2,domain))return fail(__LINE__);
        pump();
        if(!trackButton->isEnabled()||!trackButton->getToggleState()
            ||trackParam->getValue()!=1.f||phaseParam->getValue()!=1.f)return fail(__LINE__);
    }
    // All present territories can arm DECAY, even without eligible audio.
    for(int band=0;band<7;++band){
        graph->selectNode(2*band);pump();
        auto* request=p->apvts.getParameter(PRISMVSTAudioProcessor::bandTerritoryControlId(band,"decay"));
        if(!request||!trackButton->isEnabled())return fail(__LINE__);
        request->setValueNotifyingHost(0.f);pump();
        trackButton->triggerClick();pump();
        if(!trackButton->getToggleState()||request->getValue()!=1.f)return fail(__LINE__);
        trackButton->triggerClick();pump();
        if(trackButton->getToggleState()||request->getValue()!=0.f)return fail(__LINE__);
    }
    trackParam->setValueNotifyingHost(1.f);
    graph->selectNode(4);pump();
    if(!trackButton->isEnabled()||!trackButton->getToggleState())return fail(__LINE__);
    phaseParam->setValueNotifyingHost(0.f);
    trackParam->setValueNotifyingHost(0.f);
    pump();
    // A fixed cell must not move when the FFT envelope changes.
    using scalpel::optics::planarMatrixGrid;
    const auto at=[&](float x,float y,float level){
        return planarMatrixGrid(x/720.f,(y/144.f-1.f+level)/level,level,720,144);
    };
    for(float level:{.7f,.8f}){
        if(at(40.f,54.f,level)<.7f||at(50.f,84.f,level)<.6f||at(50.f,54.f,level)>.05f)return fail(__LINE__);
    }
    if(std::abs(at(40.f,54.f,.7f)-at(40.f,54.f,.8f))>1.e-4f
        ||planarMatrixGrid(.5f,-.1f,.5f,720,144)!=0.f)return fail(__LINE__);
    std::cout<<"WP09D.55B: optical placement, 8 fused factory magnet positions / 14 logical anchors, routing, retained PHASE and fixed MATRIX cells passed\n";

    for(const auto* page:{"BAND MODE","CARVE"}){
        if(!choose(page)||!choose("ON"))return fail(__LINE__);
        if(!button("ON")->getToggleState()||button("OFF")->getToggleState())return fail(__LINE__);
        if(!choose("OFF")||button("ON")->getToggleState()||!button("OFF")->getToggleState())return fail(__LINE__);
    }
    for(const auto* name:{"STEREO","MID","SIDE"}){
        if(!choose(name))return fail(__LINE__);int selected=0;for(const auto* n:{"STEREO","MID","SIDE"})selected+=button(n)->getToggleState();
        if(selected!=1||!button(name)->getToggleState())return fail(__LINE__);
    }
    // CELESTIAL: preserve native control rectangles and render every pressure
    // and confirmation phase on software images without touching parameters.
    for(const auto* name:{"GRAPH POWER","X-RAY","RESET","STEREO","MID","SIDE"}){
        auto* b=button(name);if(!b||!dynamic_cast<OmnisClackButton*>(b))return fail(__LINE__);
        const juce::String n(name);
        const auto expected=n=="GRAPH POWER"?juce::Rectangle<int>{33,394,64,34}:
            n=="X-RAY"?scalpel::reference::analyzerXray():n=="RESET"?scalpel::reference::analyzerReset():
            scalpel::reference::masterButton(n=="STEREO"?0:n=="MID"?1:2);
        if(b->getBounds()!=expected)return fail(__LINE__);
        const bool original=b->getToggleState();
        for(bool selected:{false,true}){
            b->setToggleState(selected,juce::dontSendNotification);
            for(double pressure:{0.,.25,.5,.75,1.})for(double signal:{0.,.5,1.}){
                juce::Image frame(juce::Image::ARGB,b->getWidth(),b->getHeight(),true,juce::SoftwareImageType{});
                {juce::Graphics g(frame);scalpel::omnis::oled(g,*b,false,pressure>0.,pressure,signal);}
                for(int y=0;y<frame.getHeight();++y)for(int x=0;x<frame.getWidth();++x){
                    const auto c=frame.getPixelAt(x,y);
                    if(std::abs((int)c.getRed()-(int)c.getGreen())>18||
                       std::abs((int)c.getGreen()-(int)c.getBlue())>18){
                        std::cerr<<"CELESTIAL chromatic pixel "<<name<<" at "<<x<<','<<y<<'\n';return fail(__LINE__);
                    }
                }
            }
        }
        b->setToggleState(original,juce::dontSendNotification);
    }
    std::cout<<"CELESTIAL native geometry and neutral material phases passed\n";
    // Exercise the precision detents, needle halo and independent tick JUKE.
    SurgeryLookAndFeel laf;laf.setOmnisEnabled(true);juce::Slider dial;dial.setBounds(0,0,168,166);
    int previousRed=-1;
    for(float value:{0.f,.5f,1.f}){
        // Reference pixel assertions use a software surface and finish drawing
        // before readback. Windows native image contexts may defer their writes.
        juce::Image im(juce::Image::ARGB,168,130,true,juce::SoftwareImageType{});
        {juce::Graphics g(im);laf.drawRotarySlider(g,0,0,168,130,value,0,0,dial);}
        int red=0;for(int y=0;y<130;++y)for(int x=0;x<168;++x){const auto c=im.getPixelAt(x,y);red+=c.getRed()>c.getGreen()+25&&c.getRed()>c.getBlue()+20;}
        std::cout<<"OMNIS software rotary value="<<value<<" red_pixels="<<red<<'\n';
        if(red<=0||(previousRed>=0&&red<previousRed+40))return fail(__LINE__);
        previousRed=red;
    }
    // True zero-gain energy must illuminate only the outer tick tips.
    dial.setComponentID("band-gain-dial");
    auto render=[&](float level){
        juce::Image im(juce::Image::ARGB,168,130,true,juce::SoftwareImageType{});
        laf.setDialMaterial(level,0.f,0.f,0.f);
        {juce::Graphics g(im);laf.drawRotarySlider(g,0,0,168,130,.5f,0,0,dial);}
        return im;
    };
    const auto dry=render(0.f),wet=render(.60f);
    // The host-facing LookAndFeel must keep the entire face and needle static.
    // At zero gain the only energy-dependent pixels are the outer tick tips.
    int changedTicks=0;
    for(int y=0;y<130;++y)for(int x=0;x<168;++x){
        if(wet.getPixelAt(x,y)==dry.getPixelAt(x,y))continue;
        const float dx=x-84.f,dy=y-scalpel::omnis::controls::localRotaryY;
        const float distanceSquared=dx*dx+dy*dy;
        if(distanceSquared<55.f*55.f||distanceSquared>63.f*63.f)return fail(__LINE__);
        ++changedTicks;
    }
    if(changedTicks<20)return fail(__LINE__);
    for(const auto* value:{"-60.00 dB","60.00 dB","20000.00 Hz","20.00 Hz","100.0","-9.0 dB","+9.0 dB"}){
        juce::Image im(juce::Image::ARGB,168,31,true,juce::SoftwareImageType{});
        {juce::Graphics g(im);scalpel::omnis::number(g,value,{0,0,168,31},true);}
        for(int y=0;y<31;++y)if(im.getPixelAt(0,y).getAlpha()||im.getPixelAt(167,y).getAlpha())return fail(__LINE__);
    }
    std::cout<<"OMNIS UI contract: protected C01 bounds/scale; 3 sizes x 3 modes; neutral OLED colours; shared rotary; native ON/OFF and exclusive MASTER passed\n";
    return true;
}
