#pragma once
#include "ScalpelOmnis.h"
#include <cstdint>

namespace scalpel::omnis {
// Presentation only. No brand other than the product wordmark.
inline void crtGlass(juce::Graphics& g,juce::Rectangle<float> r,float mx=0.f,float my=0.f,bool online=false){
    juce::Graphics::ScopedSaveState scope(g);g.reduceClipRegion(r.toNearestInt());
    if(!online){
        juce::ColourGradient glass(juce::Colour(0xff24292e),r.getCentreX()-r.getWidth()*.22f,r.getY(),
                                   juce::Colour(0xff030405),r.getRight(),r.getBottom(),true);
        g.setGradientFill(glass);g.fillRoundedRectangle(r,4.f);
    }
    juce::Path sheen;const float x=r.getX()+mx*.9f,y=r.getY()+my*.9f;
    sheen.startNewSubPath(x-r.getWidth()*.13f,y-24.f);
    sheen.lineTo(x+r.getWidth()*.29f,y-24.f);
    sheen.quadraticTo(x+r.getWidth()*.51f,y+r.getHeight()*.59f,x+r.getWidth()*.78f,y+r.getHeight()+24.f);
    sheen.lineTo(x+r.getWidth()*.37f,y+r.getHeight()+24.f);sheen.closeSubPath();
    juce::ColourGradient light(juce::Colour(0xffc4d3e5).withAlpha(online?.050f:.15f),x,y,
                              juce::Colours::transparentWhite,r.getCentreX(),r.getBottom(),false);
    g.setGradientFill(light);g.fillPath(sheen);
    g.setColour(juce::Colours::white.withAlpha(online?.045f:.08f));
    juce::Path rim;rim.startNewSubPath(r.getX()+5,r.getY()+9);
    rim.quadraticTo(r.getCentreX(),r.getY()-3,r.getRight()-5,r.getY()+9);
    g.strokePath(rim,juce::PathStrokeType(.8f));
    g.setColour(juce::Colours::black.withAlpha(.35f));g.drawRoundedRectangle(r.reduced(1),4.f,1.f);
}
inline const juce::Image& crtNoise(int frame){
    // Small precomputed textures; coherent row bias and independent fine-grain
    // samples form a grayscale analog raster. No external assets or audio work.
    static const auto textures=[]{
        std::array<juce::Image,12> images;
        std::uint32_t seed=0x71c229u;
        const auto rng=[&](){seed=1664525u*seed+1013904223u;return int(seed>>24);};
        for(auto& im:images){
            im=juce::Image(juce::Image::RGB,256,96,false);
            for(int y=0;y<96;++y){
                const int row=(rng()-128)/5;
                for(int x=0;x<256;++x){
                    const auto v=(juce::uint8)juce::jlimit(0,255,rng()+row);
                    im.setPixelAt(x,y,juce::Colour(v,v,v));
                }
            }
        }
        return images;
    }();
    return textures[(size_t)((frame%12+12)%12)];
}
inline void crtStatic(juce::Graphics& g,juce::Rectangle<float> r,float time,float strength){
    if(strength<=.001f)return;
    juce::Graphics::ScopedSaveState scope(g);g.reduceClipRegion(r.toNearestInt());
    const auto& noise=crtNoise(int(time*22.f));
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.setOpacity(juce::jlimit(0.f,.65f,strength));
    for(int y=0;y<96;y+=4){
        const float q=std::sin(y*.17f+time*6.f);
        const float drift=std::abs(q)>.90f?q*9.f:0.f;
        const float h=r.getHeight()/96.f;
        g.drawImage(noise,juce::roundToInt(r.getX()+drift),juce::roundToInt(r.getY()+h*y),
                    juce::roundToInt(r.getWidth()),juce::roundToInt(4*h+1.f),0,y,256,4);
    }
    const float scan=r.getY()+r.getHeight()*std::fmod(time*.55f,1.f);
    g.setColour(juce::Colours::black.withAlpha(.18f*strength));g.fillRect(r.getX(),scan-7,r.getWidth(),14.f);
    g.setColour(juce::Colours::black.withAlpha(.17f*strength));
    for(float y=r.getY();y<r.getBottom();y+=3.f)g.drawHorizontalLine(juce::roundToInt(y),r.getX(),r.getRight());
}
inline void crtIgnition(juce::Graphics& g,juce::Rectangle<float> r,float p,float mx,float my){
    const auto ease=[](float a){return float(smooth(a));};
    crtGlass(g,r,mx,my);
    const float noise=ease(p/.08f)*(1.f-ease((p-.23f)/.33f))*.58f;
    crtStatic(g,r,p*1.8f,noise);
    const float grid=ease((p-.16f)/.21f)*(1.f-ease((p-.69f)/.24f));
    const float letter=ease((p-.30f)/.13f)*(1.f-ease((p-.79f)/.21f));
    juce::Graphics::ScopedSaveState scope(g);g.reduceClipRegion(r.toNearestInt());
    if(grid>.001f){
        const auto refract=[&](float x,float y){
            const float q=(x*x*.28f+y*y)/.11f;
            const float scale=1.f+.28f*grid/((1.f+q)*(1.f+q));
            return juce::Point<float>{r.getCentreX()+x*r.getWidth()*scale+mx*.4f,
                                       r.getCentreY()+y*r.getHeight()*scale+my*.4f};
        };
        for(int axis=0;axis<2;++axis)for(int i=-12;i<=12;++i){
            juce::Path path;
            for(int j=-20;j<=20;++j){
                const auto pt=axis?refract(j*.03f,i*.05f):refract(i*.05f,j*.03f);
                if(j==-20)path.startNewSubPath(pt);else path.lineTo(pt);
            }
            g.setColour(juce::Colour(0xffff2948).withAlpha(grid*(i%4==0?.42f:.19f)));
            g.strokePath(path,juce::PathStrokeType(.8f));
        }
    }
    if(letter>.001f){
        auto title=r.withSizeKeepingCentre(r.getWidth()*.92f,66.f);
        g.setColour(juce::Colour(0xffeb1d41).withAlpha(letter*.22f));
        g.drawLine(title.getX(),title.getCentreY()+27,title.getRight(),title.getCentreY()+27,.9f);
        text(g,"SCALPEL +",title,54.f,letter*.97f,true,5.f,0,true);
    }
    crtGlass(g,r,mx,my,true);
}
inline void crtShutdown(juce::Graphics& g,juce::Rectangle<float> r,const juce::Image& source,
                        float dpi,float p,float mx,float my){
    crtGlass(g,r,mx,my);
    const auto ease=[](float a){return float(smooth(a));};
    juce::Graphics::ScopedSaveState scope(g);g.reduceClipRegion(r.toNearestInt());
    const float fold=ease((p-.28f)/.32f),pinch=ease((p-.57f)/.24f);
    const float width=std::max(.001f,1.f-pinch),height=std::max(.005f,1.f-fold);
    const float drift=std::sin(float(pi)*ease((p-.04f)/.53f));
    if(source.isValid()&&p<.82f){
        const float alpha=1.f-ease((p-.31f)/.50f);
        g.setOpacity(alpha);
        constexpr int strips=36;
        for(int i=0;i<strips;++i){
            const float u=i/float(strips),h=r.getHeight()/strips;
            const float w=r.getWidth()*width*(1.f-.035f*fold*std::sin(u*float(pi)));
            const float j=drift*(std::sin(i*.62f+p*29.f)*14.f+(i%7==0?6.f:-1.f));
            g.drawImage(source,juce::roundToInt(r.getCentreX()-w*.5f+j),juce::roundToInt(r.getCentreY()+(u-.5f)*r.getHeight()*height),
                        std::max(1,juce::roundToInt(w)),std::max(1,juce::roundToInt(h*height+1.f)),
                        juce::roundToInt(r.getX()*dpi),juce::roundToInt((r.getY()+i*h)*dpi),
                        juce::roundToInt(r.getWidth()*dpi),std::max(1,juce::roundToInt(h*dpi)));
        }
        g.setOpacity(1.f);
        if(p>.02f&&p<.31f){
            const float scan=r.getY()+r.getHeight()*ease((p-.02f)/.29f);
            juce::ColourGradient beam(juce::Colours::transparentBlack,0,scan-25.f,
                                      juce::Colour(0xffff4563).withAlpha(.43f),0,scan,false);
            g.setGradientFill(beam);g.fillRect(r.getX(),scan-25.f,r.getWidth(),25.f);
            g.setColour(juce::Colours::black.withAlpha(.45f));g.fillRect(r.getX(),r.getY(),r.getWidth(),std::max(0.f,scan-r.getY()-25.f));
        }
        crtStatic(g,r,p*2.6f,ease(p/.08f)*(1.f-ease((p-.18f)/.18f))*.25f);
    }
    const float line=ease((p-.43f)/.13f)*(1.f-ease((p-.67f)/.19f));
    if(line>.001f){
        const float half=r.getWidth()*.48f*width;
        g.setColour(juce::Colour(0xfffd294d).withAlpha(line*.22f));
        g.drawLine(r.getCentreX()-half,r.getCentreY(),r.getCentreX()+half,r.getCentreY(),6.f);
        g.setColour(juce::Colour(0xffffbdc9).withAlpha(line*.85f));
        g.drawLine(r.getCentreX()-half,r.getCentreY(),r.getCentreX()+half,r.getCentreY(),1.2f);
    }
    const float dot=ease((p-.74f)/.06f)*(1.f-ease((p-.82f)/.18f));
    if(dot>.001f){
        juce::ColourGradient light(juce::Colour(0xffffc6d4).withAlpha(dot*.70f),r.getCentreX(),r.getCentreY(),
                                   juce::Colours::transparentWhite,r.getCentreX()+25.f,r.getCentreY(),true);
        g.setGradientFill(light);g.fillEllipse(r.withSizeKeepingCentre(50.f,50.f));
    }
    crtGlass(g,r,mx,my,true);
}
}
