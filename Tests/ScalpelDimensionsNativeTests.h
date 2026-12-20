#pragma once
#include "../Source/RootsEditor.h"
#include <fstream>
#include <iostream>

inline bool verifyScalpelDimensions(){
    using namespace scalpel::omnis;
    const auto fail=[](int line){std::cerr<<"ET017 dimensional regression at "<<line<<'\n';return false;};
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    const auto save=[](const juce::Image& im,const juce::String& name){
        juce::FileOutputStream f(juce::File::getCurrentWorkingDirectory().getChildFile(name));f.setPosition(0);f.truncate();
        return juce::PNGImageFormat{}.writeImageToStream(im,f);
    };
    // Captain's BAND GAIN correction: with the measured spectrum frozen,
    // a territory gain change alone must not add a shelf or CARVE graphic.
    // Then prove a genuinely enabled CARVE still produces visible pixels.
    {
        PRISMVSTAudioProcessor fixture;fixture.prepareToPlay(48000,512);
        fixture.setCarveEditDomain(0);
        BandsGraph graph(fixture);graph.setSize(1120,420);graph.setFrozen(true);
        graph.selectNode(2);
        auto set=[&](const juce::String& id,float value){
            auto* param=fixture.apvts.getParameter(id);
            if(!param)return false;
            param->setValueNotifyingHost(param->convertTo0to1(value));return true;
        };
        const auto gainId=PRISMVSTAudioProcessor::bandTerritoryGainId(1);
        if(!set(gainId,0.f))return fail(__LINE__);
        const auto neutral=graph.createComponentSnapshot(graph.getLocalBounds());
        if(!set(gainId,12.f))return fail(__LINE__);
        const auto raised=graph.createComponentSnapshot(graph.getLocalBounds());
        if(!set(gainId,-12.f))return fail(__LINE__);
        const auto lowered=graph.createComponentSnapshot(graph.getLocalBounds());
        if(neutral.getWidth()!=raised.getWidth()||neutral.getHeight()!=raised.getHeight())return fail(__LINE__);
        // The BAND LEVEL numerical readout legitimately changes; exclude the header.
        for(int y=80;y<neutral.getHeight();++y)for(int x=0;x<neutral.getWidth();++x)
            if(neutral.getPixelAt(x,y)!=raised.getPixelAt(x,y)||neutral.getPixelAt(x,y)!=lowered.getPixelAt(x,y)){
                std::cerr<<"BAND GAIN altered frozen graph pixels\n";return fail(__LINE__);
            }
        if(!set(PRISMVSTAudioProcessor::carveId(1,0,"on"),1.f)||
           !set(PRISMVSTAudioProcessor::carveId(1,0,"gain_db"),-12.f))return fail(__LINE__);
        const auto carved=graph.createComponentSnapshot(graph.getLocalBounds());
        bool differs=false;
        for(int y=80;y<neutral.getHeight()&&!differs;++y)for(int x=0;x<neutral.getWidth();++x)
            if(neutral.getPixelAt(x,y)!=carved.getPixelAt(x,y)){differs=true;break;}
        if(!differs)return fail(__LINE__);
        // R08: the enabled CARVE must remain visible when focus moves to
        // any of the other six bands, on every shelf, even with FFT frozen.
        const auto active=PRISMVSTAudioProcessor::carveId(1,0,"on");
        const auto stored=fixture.apvts.getRawParameterValue(PRISMVSTAudioProcessor::carveId(1,0,"hz"))->load();
        for(int mode:{0,1,3}){
            graph.setPresentation(mode,0);
            for(int band=0;band<7;++band){
                graph.selectNode(band*2);
                if(!set(active,1.f))return fail(__LINE__);
                const auto withCarve=graph.createComponentSnapshot(graph.getLocalBounds());
                if(!set(active,0.f))return fail(__LINE__);
                const auto withoutCarve=graph.createComponentSnapshot(graph.getLocalBounds());
                int changed=0;
                for(int y=80;y<withCarve.getHeight();++y)for(int x=0;x<withCarve.getWidth();++x)
                    changed+=withCarve.getPixelAt(x,y)!=withoutCarve.getPixelAt(x,y);
                if(changed<80){std::cerr<<"R08 CARVE lost on shelf "<<mode<<" focus "<<band<<'\n';return fail(__LINE__);}
                if(fixture.apvts.getRawParameterValue(PRISMVSTAudioProcessor::carveId(1,0,"hz"))->load()!=stored)return fail(__LINE__);
            }
        }
        std::cout<<"R08: CARVE visibility across all seven band selections and three shelves PASS\n";
        // R12: test contour changes, not merely the presence of a marker.
        graph.selectNode(2);graph.setPresentation(1,0);
        const auto id=[&](const char* name){return PRISMVSTAudioProcessor::carveId(1,0,name);};
        if(!set(active,1)||!set(id("gain_db"),-18)||!set(id("filter_type"),0)||!set(id("steepness"),0)||!set(id("q"),.7f))return fail(__LINE__);
        const auto wide=graph.createComponentSnapshot(graph.getLocalBounds());
        if(!set(id("q"),6.f))return fail(__LINE__);
        const auto narrow=graph.createComponentSnapshot(graph.getLocalBounds());
        auto pixels=[](const juce::Image& a,const juce::Image& b){
            int n=0;for(int y=80;y<a.getHeight();++y)for(int x=0;x<a.getWidth();++x)n+=a.getPixelAt(x,y)!=b.getPixelAt(x,y);return n;
        };
        const int qPixels=pixels(wide,narrow);
        std::cout<<"R12.1 Bell Q contour changed pixels "<<qPixels<<" raw Q "
                 <<fixture.apvts.getRawParameterValue(id("q"))->load()<<'\n';
        if(qPixels<80){std::cerr<<"R12 Bell Q contour unchanged\n";return fail(__LINE__);}
        if(!set(id("steepness"),3.f))return fail(__LINE__);
        const auto surgical=graph.createComponentSnapshot(graph.getLocalBounds());
        const int steepPixels=pixels(narrow,surgical);
        std::cout<<"R12.1 Bell steepness changed pixels "<<steepPixels<<'\n';
        if(steepPixels<80)return fail(__LINE__);
        for(int mode:{0,1,3}){
            graph.setPresentation(mode,0);
            for(int type=0;type<10;++type){
                if(!set(id("filter_type"),(float)type)||!set(active,1))return fail(__LINE__);
                const auto on=graph.createComponentSnapshot(graph.getLocalBounds());
                if(!set(active,0))return fail(__LINE__);
                const auto off=graph.createComponentSnapshot(graph.getLocalBounds());
                if(pixels(on,off)<80){std::cerr<<"R12 invisible type "<<type<<" shelf "<<mode<<'\n';return fail(__LINE__);}
            }
        }
        std::cout<<"R12: actual shelf IDs, ten visible types, Q and steepness contour changes PASS\n";
        // R10.10 field report: a -36.59 dB low shelf at 70.84 Hz used
        // to paint a faint U-shaped estimate in addition to its own target.
        // Read the real isolated CARVE raster, not a synthetic illustration.
        // The reported Band 1 was widened to approximately 20–200 Hz.
        // The factory band ends at 60 Hz, so 70.84 Hz would correctly be
        // excluded there. Move both linked seams while preserving validity.
        auto reportedLayout=fixture.magneticBandModel();
        reportedLayout.bands[0].right=200.;
        reportedLayout.bands[1].left=200.;
        reportedLayout.bands[1].right=225.;
        reportedLayout.bands[2].left=225.;
        if(!reportedLayout.valid())return fail(__LINE__);
        fixture.setMagneticBandModel(reportedLayout);
        const auto committed=fixture.magneticBandModel();
        if(committed.bands[0].left!=20.||committed.bands[0].right!=200.)return fail(__LINE__);
        graph.selectNode(0);graph.setPresentation(1,0);
        const auto low=[&](const char* field){return PRISMVSTAudioProcessor::carveId(0,0,field);};
        if(!set(low("on"),1)||!set(low("hz"),70.84f)||!set(low("gain_db"),-36.59f)
           ||!set(low("q"),.3f)||!set(low("steepness"),0))return fail(__LINE__);
        const auto take=[&](int type){
            if(!set(low("filter_type"),(float)type))return juce::Image{};
            graph.createComponentSnapshot(graph.getLocalBounds());
            return graph.carveOverlayForDiagnostics();
        };
        const auto shelfOnly=[&](const juce::Image& im){
            if(!im.isValid()){std::cerr<<"R10.10 invalid CARVE raster\n";return false;}
            const float scale=(float)im.getWidth()/graph.getWidth();
            const auto band=fixture.magneticBandModel().bands[0];
            const auto plot=scalpel::reference::plotLocal();
            const float xlo=(plot.getX()+plot.getWidth()*(float)prism::bands::visual::graphUnit((float)band.left))*scale;
            const float xhi=(plot.getX()+plot.getWidth()*(float)prism::bands::visual::graphUnit((float)band.right))*scale;
            int columns=0;
            for(int x=0;x<im.getWidth();++x){
                int first=im.getHeight(),last=-1;
                for(int y=0;y<im.getHeight();++y)if(im.getPixelAt(x,y).getAlpha()>20){
                    first=std::min(first,y);last=std::max(last,y);
                }
                if(last<0)continue;
                ++columns;
                // A single thin contour must stay within its territory and
                // cannot contain a second separated trace in any column.
                if(x<xlo-2*scale||x>xhi+2*scale||last-first>juce::jmax(5,juce::roundToInt(7*scale))){
                    std::cerr<<"R10.10 shelf duplicate or foreign pixels at column "<<x
                        <<" span "<<last-first<<'\n';return false;
                }
            }
            if(columns<=30)std::cerr<<"R10.10 shelf contour coverage: "<<columns<<'\n';
            return columns>30;
        };
        const auto firstShelf=take(1);
        if(!shelfOnly(firstShelf))return fail(__LINE__);
        if(!save(firstShelf,"omnis-carve-single-low-shelf.png")){std::cerr<<"R10.10 PNG output failed\n";return fail(__LINE__);}
        const auto bell=take(0);if(!bell.isValid())return fail(__LINE__);
        const auto replayedShelf=take(1);
        if(!shelfOnly(replayedShelf)||replayedShelf.getBounds()!=firstShelf.getBounds())return fail(__LINE__);
        for(int y=0;y<firstShelf.getHeight();++y)for(int x=0;x<firstShelf.getWidth();++x)
            if(firstShelf.getPixelAt(x,y)!=replayedShelf.getPixelAt(x,y))return fail(__LINE__);
        const auto highShelf=take(3);
        if(!shelfOnly(highShelf)||!save(highShelf,"omnis-carve-single-high-shelf.png"))return fail(__LINE__);
        std::cout<<"R10.10 single shelf target; Bell-to-shelf raster identical; no duplicate trace PASS\n";

    }
    // Exact slot identity across all 21 band/domain owners. Disabled
    // occupied records must never be overwritten by auto-allocation.
    {
        PRISMVSTAudioProcessor p;p.prepareToPlay(48000,512);
        const auto layout=p.magneticBandModel();
        for(int band=0;band<7;++band)for(int domain=0;domain<4;++domain){
            const auto& b=layout.bands[(size_t)band];
            const double hz=std::sqrt(b.left*b.right);
            for(int slot=0;slot<4;++slot){
                if(p.freeCarveSlot(band,domain)!=slot||p.addNeutralCarve(band,domain,hz)!=slot){
                    std::cerr<<"R09 allocation "<<band<<"/"<<domain<<"/"<<slot<<'\n';return fail(__LINE__);
                }
                auto* on=p.apvts.getParameter(p.domainCarveId(band,slot,domain,"on"));
                on->setValueNotifyingHost(0.f);
            }
            if(p.freeCarveSlot(band,domain)!=-1||p.addNeutralCarve(band,domain,hz)!=-1)return fail(__LINE__);
            p.removeCarve(band,1,domain);
            if(p.freeCarveSlot(band,domain)!=1||p.addNeutralCarve(band,domain,hz)!=1)return fail(__LINE__);
        }
        std::cout<<"R13.2 all 112 CARVE allocations and explicit slot reuse PASS\n";
    }
    PRISMVSTAudioProcessor p;p.prepareToPlay(48000,512);
    if(p.apvts.getRawParameterValue("aura_color")->load()!=0.f||
       p.apvts.getRawParameterValue("black_blood_enabled")->load()!=0.f||
       p.apvts.getRawParameterValue("black_blood_optics")->load()!=3.f||
       p.apvts.getRawParameterValue("analyze_custom_rgb")->load()!=float(scalpel::visualdefaults::dialRed))return fail(__LINE__);
    std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor());
    if(e->getWidth()!=defaultWidth||e->getHeight()!=defaultHeight)return fail(__LINE__);
    juce::Button* vital=nullptr;juce::Button* xray=nullptr;
    for(auto* child:e->getChildren())if(auto* b=dynamic_cast<juce::Button*>(child)){
        if(b->getComponentID()=="black-blood-vital")vital=b;
        if(b->getButtonText()=="X-RAY")xray=b;
    }
    if(!vital||!xray||vital->isVisible()||vital->getBounds()!=controls::function(0).toNearestInt()
        ||xray->getBounds()!=juce::Rectangle<int>(1084,190,124,34))return fail(__LINE__);
    const auto* constraint=e->getConstrainer();
    if(!constraint||std::abs(constraint->getFixedAspectRatio()-editorAspect)>1.e-9||constraint->getMinimumHeight()!=524||constraint->getMaximumHeight()!=1048)return fail(__LINE__);
    e->addToDesktop(0);e->setVisible(true);pump(30);
    auto button=[&](const juce::String& text)->juce::Button*{for(auto* c:e->getChildren())if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getButtonText()==text&&b->isVisible())return b;return nullptr;};
    auto callout=[&]()->juce::Component*{
        for(auto* child:e->getChildren())if(child->getComponentID()=="analyze-custom-wheel"&&child->isVisible())
            return child;
        return nullptr;
    };
    auto outside=[&]{
        const juce::Point<float> point{10,10};
        const auto now=juce::Time::getCurrentTime();
        juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(),point,
            juce::ModifierKeys::leftButtonModifier,1,0,0,0,0,e.get(),e.get(),now,point,now,1,false);
        static_cast<juce::Component&>(*e).mouseDown(event);pump(5);
        return callout()==nullptr;
    };
    auto click=[&](const juce::String& text){auto* b=button(text);if(!b||!b->isEnabled())return false;
        b->triggerClick();pump(25);
        if(text=="CUSTOM"){
            if(!callout()){std::cerr<<"CUSTOM click did not show wheel\n";return false;}
            if(!outside()){std::cerr<<"CUSTOM outside dismissal failed\n";return false;}
        }
        return true;};
    std::ofstream measurements("surgery-et017-measured-bounds.csv");
    measurements<<"mode,control,logical_x,logical_y,logical_w,logical_h,rendered_x,rendered_y,rendered_w,rendered_h,kind\n";
    auto measure=[&](const juce::String& mode,juce::Component& c,juce::String name,juce::Rectangle<float> local,juce::String kind){
        const auto physical=local.translated((float)c.getX(),(float)c.getY()).transformedBy(c.getTransform());
        const auto logical=physical.transformedBy(Layout(e->getWidth(),e->getHeight()).transform().inverted());
        measurements<<mode<<','<<name<<','<<logical.getX()<<','<<logical.getY()<<','<<logical.getWidth()<<','<<logical.getHeight()<<','<<physical.getX()<<','<<physical.getY()<<','<<physical.getWidth()<<','<<physical.getHeight()<<','<<kind<<'\n';
        return logical;
    };
    juce::Image referenceRing;int totalDials=0,cell=0;
    const std::array<const char*,8> dialNames{{"BAND GAIN","COMP CONTROL","FREQUENCY","CARVE GAIN","Q WIDTH","VISUAL DECAY","TRACE MORPH","RESONANCE"}};
    juce::Image actualControls(juce::Image::ARGB,600,600,true,juce::SoftwareImageType{});
    juce::Image comparison(juce::Image::ARGB,3*200,3*190,true,juce::SoftwareImageType{});
    for(const auto* mode:{"BAND MODE","CARVE","ANALYZE"}){
        if(!click(mode))return fail(__LINE__);
        if(e->getWidth()!=1344||e->getHeight()!=786)return fail(__LINE__);
        int dials=0;
        for(auto* c:e->getChildren())if(c->isVisible()){
            if(auto* s=dynamic_cast<juce::Slider*>(c);s&&s->getComponentID()!="master-output-trim"){
                ++dials;++totalDials;
                if(s->getWidth()!=168||s->getHeight()!=controls::dialHeight||std::abs(s->getY()+controls::localRotaryY-controls::rotaryCentreY)>.001f)return fail(__LINE__);
                const auto layout=s->getLookAndFeel().getSliderLayout(*s);
                // The ring does not move or shrink. Numeric paint and hit box
                // share the lowered registered baseline; no overlap on any dial.
                juce::GlyphArrangement ink;ink.addLineOfText(numericFont(),"0123456789.-+",0,0);
                const float gap=controls::numericBaseline+ink.getBoundingBox(0,-1,true).getY()
                    -(controls::rotaryCentreY+61.f);
                if(gap<3.f||layout.textBoxBounds.getY()!=controls::textboxTop
                    ||layout.textBoxBounds.getBottom()>s->getHeight())return fail(__LINE__);
                if(std::abs(s->getY()+layout.textBoxBounds.getY()+controls::numericOffset-controls::numericBaseline)>.001f)return fail(__LINE__);
                auto body=measure(mode,*s,juce::String(dialNames[(size_t)cell]),{84-RotaryGeometry::outer,controls::localRotaryY-RotaryGeometry::outer,2*RotaryGeometry::outer,2*RotaryGeometry::outer},"ring-reference");
                if(std::abs(body.getWidth()-123.9f)>.002f||std::abs(body.getHeight()-123.9f)>.002f)return fail(__LINE__);
                const bool wasEnabled=s->isEnabled();s->setEnabled(true);
                juce::Image ring(juce::Image::ARGB,168,130,true,juce::SoftwareImageType{});
                {juce::Graphics g(ring);s->getLookAndFeel().drawRotarySlider(g,0,0,168,130,.5f,0,0,*s);}
                s->setEnabled(wasEnabled);
                if(!referenceRing.isValid())referenceRing=ring.createCopy();
                for(int y=0;y<130;++y)for(int x=0;x<168;++x)if(ring.getPixelAt(x,y).getAlpha()!=referenceRing.getPixelAt(x,y).getAlpha())return fail(__LINE__);
                {juce::Graphics g(comparison);g.setColour(juce::Colour(0xff090a0b));g.fillRect((cell%3)*200,(cell/3)*190,200,190);
                    g.drawImageAt(ring,(cell%3)*200+16,(cell/3)*190+30);
                    text(g,juce::String(dialNames[(size_t)cell]),{(float)(cell%3)*200,(float)(cell/3)*190,200,25},11,.91f);}
                {juce::Graphics g(actualControls);g.setColour(juce::Colour(0xff090a0b));g.fillRect((cell%3)*200,(cell/3)*200,200,200);
                    g.drawImageAt(s->createComponentSnapshot(s->getLocalBounds()),(cell%3)*200+16,(cell/3)*200+30);
                    text(g,juce::String(dialNames[(size_t)cell]),{(float)(cell%3)*200,(float)(cell/3)*200,200,25},11,.91f);}
                ++cell;
            }
            if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getY()>=538){
                const auto t=b->getButtonText();const bool power=t=="ON"||t=="OFF"||t=="HEAT MAP"||t=="FREEZE"||t=="RESUME";
                const auto r=measure(mode,*b,t,b->getLocalBounds().toFloat(),"button-hit/body");
                if(t=="MUTE"){
                    if(juce::String(mode)!="BAND MODE"||std::abs(r.getWidth()-143.f)>.002f||std::abs(r.getHeight()-32.f)>.002f||std::abs(r.getCentreX()-135.f)>.002f||std::abs(r.getCentreY()-558.f)>.002f)return fail(__LINE__);
                }else if(std::abs(r.getWidth()-(power?143.f:154.f))>.002f||std::abs(r.getHeight()-(power?46.f:47.f))>.002f)return fail(__LINE__);
                if(t=="MUTE"){}else if(power){
                    const bool bottom=t=="OFF"||t=="FREEZE"||t=="RESUME";
                    if(std::abs(r.getCentreX()-135.f)>.002f||std::abs(r.getCentreY()-(bottom?676.142857f:610.142857f))>.002f)return fail(__LINE__);
                }else{
                    const bool right=t=="SOLO"||t=="LIMIT"||t=="C2"||t=="C4"||t=="REACTIVE"||t=="CUSTOM";
                    const bool bottom=(t.startsWith("PHASE")||t=="DECAY")||t=="LIMIT"||t=="C3"||t=="C4"||t=="PHANTOM"||t=="CUSTOM";
                    if(std::abs(r.getCentreX()-(right?1166.f:991.f))>.002f||std::abs(r.getCentreY()-(bottom?665.142857f:598.142857f))>.002f)return fail(__LINE__);
                }
                const auto actual=b->getBounds().toFloat().transformedBy(b->getTransform()).getCentre();
                if(e->getComponentAt(actual.toInt())!=b)return fail(__LINE__);
            }
            if(auto* b=dynamic_cast<juce::ComboBox*>(c)){
                auto body=b->getLocalBounds().toFloat().withSizeKeepingCentre(controls::carouselWidth,controls::carouselHeight);
                const auto r=measure(mode,*b,b->getY()<600?"COMPRESSION":"RATIO",body,"carousel-body");
                if(std::abs(r.getWidth()*referenceScale-242)>.002f||std::abs(r.getHeight()*referenceScale-48)>.002f)return fail(__LINE__);
            }
            if(auto* label=dynamic_cast<juce::Label*>(c);label&&(label->getText()=="HEAT MAP"||label->getText()=="FREEZE"))return fail(__LINE__);
            if(auto* label=dynamic_cast<juce::Label*>(c);label&&label->getProperties().contains("aura-baseline")){
                const float baseline=label->getY()+(float)label->getProperties()["aura-baseline"];
                if(label->getText()!="COMPRESSION"&&label->getText()!="RATIO"&&std::abs(baseline-controls::labelBaseline)>.001f)return fail(__LINE__);
            }
        }
        if(dials!=(juce::String(mode)=="BAND MODE"?2:3))return fail(__LINE__);
        if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-et017-"+juce::String(mode).replaceCharacter(' ','-')+"-1344x786.png"))return fail(__LINE__);
    }
    juce::Slider* output=nullptr;
    for(auto* c:e->getChildren())if(c->getComponentID()=="master-output-trim")output=dynamic_cast<juce::Slider*>(c);
    if(!output||!output->isVisible()||output->getBounds()!=juce::Rectangle<int>(1084,315,124,42)||
       output->getMinimum()!=-24.||output->getMaximum()!=12.)return fail(__LINE__);
    const auto outputCentre=output->getBounds().toFloat().transformedBy(output->getTransform()).getCentre();
    if(!output->isParentOf(e->getComponentAt(outputCentre.toInt()))&&e->getComponentAt(outputCentre.toInt())!=output)return fail(__LINE__);
    output->setValue(-6.,juce::sendNotificationSync);
    if(std::abs(p.apvts.getRawParameterValue("surgery_output_db")->load()+6.f)>.011f)return fail(__LINE__);
    auto* outputParam=p.apvts.getParameter("surgery_output_db");outputParam->setValueNotifyingHost(outputParam->convertTo0to1(0.f));pump(25);
    if(std::abs(output->getValue())>.011)return fail(__LINE__);
    if(totalDials!=8||!save(comparison,"omnis-et017-eight-rotaries.png")||!save(actualControls,"omnis-et017-eight-controls-native.png"))return fail(__LINE__);
    // Freeze and heat remain independent; mode changes/presentation do not turn one into the other.
    // Optical selection shares the native CARVE 2x2 rectangles.
    auto setHost=[&](const char* id,float v){auto* a=p.apvts.getParameter(id);a->setValueNotifyingHost(a->convertTo0to1(v));pump(25);};
    setHost("scalpel_xray",0.f);
    const std::array<const char*,4> opticalLabels{"PHANTOM","REACTIVE","CLOUD","CUSTOM"};
    auto lowerExclusive=[&](int selected){
        for(int j=0;j<4;++j){auto* key=button(opticalLabels[(size_t)j]);if(!key||key->getToggleState()!=(j==selected))return false;}
        return true;
    };
    for(int i=0;i<4;++i){
        auto* b=button(opticalLabels[(size_t)i]);
        if(!b||!b->isVisible()||b->getBounds()!=controls::function(i==0?2:i==2?0:i).toNearestInt())return fail(__LINE__);
        if(!click(opticalLabels[(size_t)i])){std::cerr<<"optical click failed: "<<i<<'\n';return fail(__LINE__);}
        if(!lowerExclusive(i)){std::cerr<<"optical exclusivity failed: "<<i<<'\n';return fail(__LINE__);}
        if(i==2){
            if(p.apvts.getRawParameterValue("black_blood_enabled")->load()<.5f)return fail(__LINE__);
            if(!click("CLOUD")||p.apvts.getRawParameterValue("black_blood_enabled")->load()>=.5f||!lowerExclusive(1))return fail(__LINE__);
        }else{
            if(p.apvts.getRawParameterValue("black_blood_optics")->load()!=(float)i)return fail(__LINE__);
            for(int j:{0,1,3}){auto* key=button(opticalLabels[(size_t)j]);if(!key||key->getToggleState()!=(j==i))return fail(__LINE__);}
        }
    }
    // CUSTOM must open only by user action. Exercise the actual wheel,
    // grouped mouse gestures, popup lifetime and packed RGB preset migration.
    {
        auto* parameter=p.apvts.getParameter("analyze_custom_rgb");
        if(!parameter||p.apvts.getRawParameterValue("analyze_custom_rgb")->load()!=float(scalpel::visualdefaults::factoryCustomRgb))return fail(__LINE__);
        setHost("black_blood_optics",3.f);if(callout())return fail(__LINE__);
        auto* custom=button("CUSTOM");if(!custom||button("BASIC"))return fail(__LINE__);
        custom->triggerClick();pump(25);
        auto* wheel=callout();if(!wheel)return fail(__LINE__);
        if(wheel->getWidth()!=164||wheel->getHeight()!=158)return fail(__LINE__);
        if(!e->getLocalBounds().contains(wheel->getBounds()))return fail(__LINE__);
        const auto event=[&](juce::ModifierKeys mods,juce::Point<float> point){
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),point,mods,1,0,0,0,0,wheel,wheel,juce::Time::getCurrentTime(),point,juce::Time::getCurrentTime(),1,false);
        };
        wheel->mouseDown(event(juce::ModifierKeys::leftButtonModifier,{126,68}));
        wheel->mouseUp(event(juce::ModifierKeys{},{126,68}));pump(25);
        const auto chosen=p.apvts.getRawParameterValue("analyze_custom_rgb")->load();
        if(chosen==float(scalpel::visualdefaults::factoryCustomRgb)||int(chosen)!=0xb70000)return fail(__LINE__);
        if(!outside())return fail(__LINE__);
        juce::MemoryBlock state;p.getStateInformation(state);
        auto restored=std::make_unique<PRISMVSTAudioProcessor>();
        restored->setStateInformation(state.getData(),(int)state.getSize());
        if(restored->apvts.getRawParameterValue("analyze_custom_rgb")->load()!=chosen||
           restored->apvts.getRawParameterValue("black_blood_optics")->load()!=3.f)return fail(__LINE__);
        auto xml=p.apvts.copyState().createXml();
        if(!xml)return fail(__LINE__);
        auto* saved=xml->getChildByAttribute("id","analyze_custom_rgb");if(!saved)return fail(__LINE__);
        xml->removeChildElement(saved,true);juce::MemoryBlock legacy;
        juce::AudioProcessor::copyXmlToBinary(*xml,legacy);
        restored->setStateInformation(legacy.getData(),(int)legacy.getSize());
        if(restored->apvts.getRawParameterValue("analyze_custom_rgb")->load()!=float(0x85878d))return fail(__LINE__);
        custom->triggerClick();pump(25);wheel=callout();if(!wheel)return fail(__LINE__);
        wheel->mouseDown(event(juce::ModifierKeys::leftButtonModifier,{142,145}));
        wheel->mouseUp(event(juce::ModifierKeys{},{142,145}));pump(25);
        if(p.apvts.getRawParameterValue("analyze_custom_rgb")->load()!=float(scalpel::visualdefaults::factoryCustomRgb))return fail(__LINE__);
        if(!outside())return fail(__LINE__);
        if(!click("PHANTOM")||callout())return fail(__LINE__);
    }
    // Reproduce the Captain's exact PHANTOM/LIQUID conflict and both
    // directions of every lower material transition with X-RAY disabled.
    for(int j:{0,1,3}){
        if(!click(opticalLabels[(size_t)j])||!lowerExclusive(j))return fail(__LINE__);
        if(!click("CLOUD")||!lowerExclusive(2))return fail(__LINE__);
        if(!click(opticalLabels[(size_t)j])||!lowerExclusive(j)||
           p.apvts.getRawParameterValue("black_blood_enabled")->load()>=.5f)return fail(__LINE__);
    }
    setHost("aura_color",1.f);
    if(!lowerExclusive(-1)||!button("HEAT MAP")->getToggleState())return fail(__LINE__);
    if(!click("CLOUD")||!lowerExclusive(2)||button("HEAT MAP")->getToggleState())return fail(__LINE__);
    if(!click("HEAT MAP")||!lowerExclusive(-1)||!button("HEAT MAP")->getToggleState())return fail(__LINE__);
    if(!click("PHANTOM")||!lowerExclusive(0)||button("HEAT MAP")->getToggleState())return fail(__LINE__);
    // Conflicting recalled lower values resolve to one effective material;
    // do not rewrite host automation from the timer.
    setHost("black_blood_optics",3.f);setHost("black_blood_enabled",1.f);
    if(!lowerExclusive(2)||p.apvts.getRawParameterValue("black_blood_optics")->load()!=3.f)return fail(__LINE__);
    if(!click("PHANTOM")||!lowerExclusive(0))return fail(__LINE__);
    setHost("aura_color",0.f);
    if(button("HEATMAP")||button("MUTE"))return fail(__LINE__);
    if(!click("PHANTOM"))return fail(__LINE__);
    // Captain correction: exact one companion on native controls while X-RAY
    // is active. An explicit UI choice wins over the previously chosen one.
    setHost("scalpel_xray",1.f);
    const std::array<const char*,5> companions{"PHANTOM","REACTIVE","CLOUD","CUSTOM","HEAT MAP"};
    auto exclusive=[&](int selected){
        for(int i=0;i<5;++i){auto* key=button(companions[(size_t)i]);if(!key||key->getToggleState()!=(i==selected))return false;}
        return true;
    };
    for(int i:{0,4,1,2,3,4,2,0,3}){
        if(!click(companions[(size_t)i])||!exclusive(i))return fail(__LINE__);
        if((p.apvts.getRawParameterValue("aura_color")->load()>=.5f)!=(i==4)||
           (p.apvts.getRawParameterValue("black_blood_enabled")->load()>=.5f)!=(i==2))return fail(__LINE__);
    }
    // Exact reported X-RAY OFF sequence, plus every primary mode in
    // both dimensions. Exercise the actual buttons, not just raw values.
    for(int dimension:{0,1}){
        setHost("scalpel_xray",(float)dimension);
        for(int j:{0,1,2,3}){
            if(!click(companions[(size_t)j])||!exclusive(j))return fail(__LINE__);
            if(!click("HEAT MAP")||!exclusive(4))return fail(__LINE__);
            if(!click("X-RAY")||!exclusive(4))return fail(__LINE__);
            pump(50);
            if(!exclusive(4)||p.apvts.getRawParameterValue("aura_color")->load()<.5f)return fail(__LINE__);
            if(!click("X-RAY")||!exclusive(4))return fail(__LINE__);
            if(!click(companions[(size_t)j])||!exclusive(j)||p.apvts.getRawParameterValue("aura_color")->load()>=.5f)return fail(__LINE__);
        }
    }
    // Conflicting host automation resolves without rewriting host values.
    setHost("black_blood_optics",1.f);setHost("black_blood_enabled",1.f);setHost("aura_color",1.f);
    if(!exclusive(4)||p.apvts.getRawParameterValue("black_blood_enabled")->load()<.5f)return fail(__LINE__);
    setHost("aura_color",0.f);if(!exclusive(2))return fail(__LINE__);
    setHost("black_blood_enabled",0.f);if(!exclusive(1))return fail(__LINE__);
    setHost("black_blood_optics",2.f);if(!exclusive(4))return fail(__LINE__);
    if(!click("PHANTOM")||!exclusive(0))return fail(__LINE__);
    setHost("scalpel_xray",0.f);
    // All three dials must control live host parameters bidirectionally,
    // not merely draw an approved ring. Verify centers and reopen recall.
    const std::array<const char*,3> ids{"analyze-visual-decay","analyze-trace-morph","analyze-resonance"};
    const std::array<const char*,3> params{"aura_memory","analyze_trace_morph","orca_resonance"};
    const std::array<int,3> centers{340,568,796};
    const std::array<float,3> targets{.39f,27.f,76.f};
    for(size_t i=0;i<ids.size();++i){
        juce::Slider* slider=nullptr;
        for(auto* child:e->getChildren())if(child->getComponentID()==ids[i])slider=dynamic_cast<juce::Slider*>(child);
        auto* parameter=p.apvts.getParameter(params[i]);
        if(!slider||!parameter||!slider->isVisible()||slider->getBounds()!=controls::dial(centers[i]))return fail(__LINE__);
        const float before=p.apvts.getRawParameterValue(params[i])->load();
        slider->setValue(targets[i],juce::sendNotificationSync);pump(20);
        if(std::abs(p.apvts.getRawParameterValue(params[i])->load()-targets[i])>.011f)return fail(__LINE__);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(before));pump(20);
        if(std::abs(slider->getValue()-before)>.011)return fail(__LINE__);
    }
    // Fresh editor creation is measured without forcing a test size.
    // Session restore must keep new visual parameter values, not DSP changes.
    {
        juce::MemoryBlock state;
        auto* parameter=p.apvts.getParameter("analyze_display_range");
        const float previous=p.apvts.getRawParameterValue("analyze_display_range")->load();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(96.f));
        setHost("orca_resonance",76.f);
        p.getStateInformation(state);
        auto restored=std::make_unique<PRISMVSTAudioProcessor>();
        restored->setStateInformation(state.getData(),(int)state.getSize());
        if(std::abs(restored->apvts.getRawParameterValue("analyze_display_range")->load()-96.f)>.01f||
           std::abs(restored->apvts.getRawParameterValue("orca_resonance")->load()-76.f)>.01f)return fail(__LINE__);
        setHost("orca_resonance",0.f);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(previous));pump(20);
    }
    auto* heat=button("HEAT MAP");auto* freeze=button("FREEZE");if(!heat||!freeze)return fail(__LINE__);
    const bool heatBefore=heat->getToggleState();if(!click("FREEZE")||!freeze->getToggleState()||heat->getToggleState()!=heatBefore)return fail(__LINE__);
    if(!click("HEAT MAP")||!freeze->getToggleState()||heat->getToggleState()==heatBefore)return fail(__LINE__);
    if(!click("RESUME")||freeze->getToggleState()||heat->getToggleState()==heatBefore)return fail(__LINE__);
    click("HEAT MAP");
    // The full expanded area is shielded during motion, and navigation remains above it.
    auto* reduced=p.apvts.getParameter("sonar_reduced_motion");reduced->setValueNotifyingHost(0);
    if(!click("CARVE"))return fail(__LINE__);
    juce::Component* shield=nullptr;for(auto* c:e->getChildren())if(c->getComponentID()=="aura-transition-shield")shield=c;
    if(!shield||!shield->isVisible()||shield->getHeight()<194)return fail(__LINE__);
    if(!save(e->createComponentSnapshot(e->getLocalBounds()),"omnis-et017-expanded-transition.png"))return fail(__LINE__);
    for(int n=0;n<12;++n){
        const int w=n%2?1792:896,h=n%2?1048:524;e->setSize(w,h);
        if(!click(n%2?"ANALYZE":"CARVE"))return fail(__LINE__);
        const auto point=content.getBottomRight().translated(-4,-4).transformedBy(Layout(w,h).transform());
        if(e->getComponentAt(point.toInt())!=shield)return fail(__LINE__);
    }
    pump(700);if(shield->isVisible()||!button("ANALYZE")->getToggleState())return fail(__LINE__);
    reduced->setValueNotifyingHost(1);e->setSize(defaultWidth,defaultHeight);click("BAND MODE");
    if(shield->isVisible())return fail(__LINE__);
    std::cout<<"PASS ET017:1344x786,224:131 bounds,all3 modes/8 pixel-identical rotary rings,integrated independent ANALYZE toggles,measured buttons/carousels,expanded shield and interrupted resize transitions\n";
    return true;
}
