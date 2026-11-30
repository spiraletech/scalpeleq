#pragma once
#include "../Source/RootsEditor.h"
#include <fstream>
inline bool verifyChassis105(){
    auto processor=std::make_unique<PRISMVSTAudioProcessor>();processor->prepareToPlay(48000,512);
    std::unique_ptr<juce::AudioProcessorEditor> base(processor->createEditor());auto* editor=dynamic_cast<RootsEditor*>(base.get());if(!editor)return false;
    RootsGraph* graph=nullptr;for(auto* child:editor->getChildren())if(auto* g=dynamic_cast<RootsGraph*>(child))graph=g;
    if(!graph)return false;
    std::ofstream csv("surgery-chassis-resize.csv");csv<<"width,height,scale,raster_w,raster_h,border_corner_error,signal_peak_db,snapshot_ms\n";
    juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;juce::Random noise(8015);
    // 1.0.6 is a snap-locked 224:131 product face. Exercise the shipped minimum,
    // default and maximum plus two intermediate sizes; arbitrary host aspect
    // ratios are rejected by the editor constrainer and are not release states.
    const std::array<juce::Point<int>,5> sizes{{{1344,786},{896,524},{1792,1048},{1120,655},{1568,917}}};
    for(auto size:sizes){
        editor->setSize(size.x,size.y);
        for(auto* child:editor->getChildren())if(auto* grip=dynamic_cast<juce::ResizableCornerComponent*>(child)){
            if(!grip->getTransform().isIdentity()||grip->getBounds().getRight()!=size.x||grip->getBounds().getBottom()!=size.y)return false;
        }
        for(auto* child:editor->getChildren())if(child->isVisible()&&dynamic_cast<juce::ResizableCornerComponent*>(child)==nullptr){
            const auto bounds=child->getBoundsInParent().toFloat();
            if(!scalpel::omnis::Layout(size.x,size.y).physical({0,0,1280,scalpel::omnis::designHeight}).toFloat().expanded(2).contains(bounds)){
                std::cerr<<"Chassis: control overlaps frame "<<child->getName()<<" bounds="<<bounds.toString()<<'\n';return false;
            }
        }
        for(int n=0;n<24;++n){
            for(int i=0;i<512;++i){const float v=(noise.nextFloat()*2-1)*.16f;audio.setSample(0,i,v);audio.setSample(1,i,v);}
            processor->processBlock(audio,midi);if(n%4==3)juce::MessageManager::getInstance()->runDispatchLoopUntil(12);
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
        if(!graph->spectralMetrics().signalPresent)return false;
        int index=0;
        for(float scale:{1.f,1.25f,1.5f}){
            const auto start=std::chrono::steady_clock::now();
            auto shot=editor->createComponentSnapshot(editor->getLocalBounds(),true,scale);
            const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            const auto raster=editor->backgroundRasterSize();
            if(std::abs(raster.x-juce::roundToInt(size.x*scale))>2||std::abs(raster.y-juce::roundToInt(size.y*scale))>2){
                std::cerr<<"Chassis: stale DPI cache "<<raster.x<<','<<raster.y<<" scale "<<scale<<'\n';return false;
            }
            // The shipped face fills the complete constrained editor at every
            // supported size/DPI. Near-black recessed trim is a valid painted
            // material, so luminance cannot identify exposed host background.
            // Check opaque coverage plus the bezel's actual edge position.
            double error=0;int count=0;const int corner=juce::roundToInt(46*scale);
            for(int right=0;right<2;++right)for(int bottom=0;bottom<2;++bottom)
                for(int y=4;y<corner-4;++y)for(int x=4;x<corner-4;++x){
                    const auto a=shot.getPixelAt(right?shot.getWidth()-corner+x:x,bottom?shot.getHeight()-corner+y:y);
                    if(a.getFloatAlpha()<.99f)error+=1.0;
                    ++count;
                }
            error=100.0*error/count;
            if(error>1.0){std::cerr<<"Chassis: exposed background in corners "<<error<<" percent\n";return false;}
            // WP07: the actual extreme corners must carry the chassis finish
            // rather than a black letterbox or transparent host surround.
            for(int x:{0,shot.getWidth()-1})for(int y:{0,shot.getHeight()-1}){
                const auto c=shot.getPixelAt(x,y);
                if(c.getFloatAlpha()<.99f||c.getBrightness()<.04f){
                    std::cerr<<"WP07 black or transparent editor corner\n";return false;
                }
            }
            // 1.0.5 is a strict 224:131 product face. Extreme host aspect ratios
            // letterbox instead of stretching the vent slots or circular knobs.
            // Validate the transformed console perimeter, not the host window edge.
            const auto faceTransform=scalpel::omnis::Layout(size.x,size.y).transform();
            const juce::Rectangle<float> enclosure(0,0,1280,scalpel::omnis::designHeight);
            for(auto logical:{juce::Point<float>(2,enclosure.getCentreY()),juce::Point<float>(1277,enclosure.getCentreY()),
                              juce::Point<float>(640,enclosure.getY()+3),juce::Point<float>(640,enclosure.getBottom()-3)}){
                const auto point=logical.transformedBy(faceTransform);
                const int px=juce::jlimit(0,shot.getWidth()-1,juce::roundToInt(point.x*scale));
                const int py=juce::jlimit(0,shot.getHeight()-1,juce::roundToInt(point.y*scale));
                if(shot.getPixelAt(px,py).getFloatAlpha()<.99f){
                    std::cerr<<"Chassis: disconnected 1.0.5 console edge\n";return false;
                }
                const int radius=juce::jmax(2,juce::roundToInt(2.0f*size.x/1120.0f*scale));
                float bezel=0.f;
                for(int dy=-radius;dy<=radius;++dy)for(int dx=-radius;dx<=radius;++dx)
                    bezel=juce::jmax(bezel,shot.getPixelAt(juce::jlimit(0,shot.getWidth()-1,px+dx),
                        juce::jlimit(0,shot.getHeight()-1,py+dy)).getBrightness());
                // OMNIS has a restrained, directionally shaded edge, not the old chrome bezel.
                if(bezel<.04f){std::cerr<<"Chassis: bezel displaced from locked edge\n";return false;}
            }
            const auto top=surgery::rack::StormChassis::top(size.x);
            if(top.getCentreX()!=size.x*.5f||top.getBottom()>40)return false;
            for(bool right:{false,true}){const auto tube=surgery::rack::StormChassis::side(size.x,size.y,right);if(tube.getY()!=52||tube.getBottom()!=size.y-52)return false;}
            const auto name="surgery-ui-chassis-"+juce::String(size.x)+"x"+juce::String(size.y)+"-"+juce::String((int)(scale*100))+".png";
            juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile(name));out.setPosition(0);out.truncate();
            if(!juce::PNGImageFormat().writeImageToStream(shot,out))return false;
            csv<<size.x<<','<<size.y<<','<<scale<<','<<raster.x<<','<<raster.y<<','<<error<<','<<graph->spectralMetrics().loudestDb<<','<<ms<<'\n';++index;
        }
    }
    // Fast repeated logical resizes/moves while audio continues. Snapshot cost
    // above includes cold cache regeneration; steady paints are benchmarked separately.
    for(int n=0;n<16;++n){editor->setSize(840+n*48,610+n*28);editor->setTopLeftPosition(n*2,n);audio.clear();processor->processBlock(audio,midi);}
    std::cout<<"STORM CHASSIS: 15 size/DPI captures, fixed X-head corners, connected 224:131 console edges, centred chamber, control containment and cache dimensions passed\n";
    return true;
}
