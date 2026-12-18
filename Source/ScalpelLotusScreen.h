#pragma once
#include "ScalpelOmnis.h"

namespace scalpel::omnis {
// The same optical field sits behind ignition and standby. It never samples
// audio or writes into the measured analyzer, even when transport is stopped.
inline void lotusScreen(juce::Graphics& g,juce::Rectangle<float> bounds,float progress){
    juce::Graphics::ScopedSaveState scope(g);
    g.reduceClipRegion(bounds.toNearestInt());
    g.addTransform(juce::AffineTransform::scale(bounds.getWidth()/920.f,bounds.getHeight()/256.f)
                   .translated(bounds.getCentreX(),bounds.getCentreY()));
    const auto ease=[](float t){return float(smooth(t));};
    const float t=juce::jlimit(0.f,1.f,progress);
    const float open=ease(t/.42f)*(1.f-ease((t-.80f)/.20f));
    const float show=ease((t-.18f)/.28f)*(1.f-ease((t-.77f)/.20f));
    const float sweep=ease((t-.04f)/.88f);
    const float cx=-540.f+1080.f*sweep;
    const juce::Rectangle<float> pane(-462,-130,924,260);
    const juce::Colour ice(0xffa2e5f5),ruby(0xffff4054);
    juce::ColourGradient glass(juce::Colour(0xff14232f),0,-26,juce::Colour(0xff030507),0,320,true);
    glass.addColour(.45,juce::Colour(0xff0b111b));
    g.setGradientFill(glass);g.fillRect(pane);
    // Bend both rulings with the same radial lens and a travelling caustic.
    const auto refract=[&](float x,float y){
        const float q=(x*x*.32f+y*y)/9800.f;
        const float gain=1.f+(.46f+.36f*open)/((1.f+q)*(1.f+q));
        const float dx=(x-cx)/37.f;
        return juce::Point<float>(x*gain+open*11.f*dx/(1.f+dx*dx),y*gain);
    };
    for(int axis=0;axis<2;++axis){
        const int lines=axis?7:20;
        for(int i=-lines;i<=lines;++i){
            juce::Path path;
            const int span=axis?480:144;
            for(int j=-span;j<=span;j+=12){
                const auto pt=axis?refract(float(j),i*20.f):refract(i*24.f,float(j));
                if(j==-span)path.startNewSubPath(pt);else path.lineTo(pt);
            }
            g.setColour(ice.withAlpha((i%4==0?.16f:.075f)+open*.055f));
            g.strokePath(path,juce::PathStrokeType(.7f));
        }
    }
    const float y0=24.f-37.f*show;
    const float scale=.78f+.22f*open;
    const float spread=.94f+.36f*open;
    // Seven paired curves share a base. The secondary contour is a
    // displaced red reflection in the glass, strongest at the outer edge.
    for(int i=-3;i<=3;++i){
        const float u=float(i)/3.f;
        const float x=112.f*u*spread*scale;
        const float y=y0-(88.f-63.f*u*u)*scale;
        const float w=(32.f-12.f*std::abs(u))*scale;
        juce::Path leaf;
        leaf.startNewSubPath(0.f,y0);
        leaf.cubicTo(x*.26f-w,y0-12.f,x*.73f-w,y+18.f,x,y);
        leaf.cubicTo(x*.73f+w,y+18.f,x*.26f+w,y0-12.f,0.f,y0);
        leaf.closeSubPath();
        juce::ColourGradient coat(ice.withAlpha(.10f+.19f*open),x,y,
                                  ruby.withAlpha(.025f+.05f*open),0,y0,false);
        g.setGradientFill(coat);g.fillPath(leaf);
        g.setColour(ruby.withAlpha(.23f+.32f*open));
        g.strokePath(leaf,juce::PathStrokeType(1.1f),juce::AffineTransform::translation(1.7f*u,1.5f));
        g.setColour(ice.withAlpha(.35f+.51f*open));
        g.strokePath(leaf,juce::PathStrokeType(.9f));
        g.setColour(ice.withAlpha((1.f-show)*.10f));
        g.strokePath(leaf,juce::PathStrokeType(.8f),juce::AffineTransform::scale(1.f,-.52f).translated(0,y0*1.52f+4));
    }
    const float half=102.f+294.f*open;
    for(float sign:{-1.f,1.f}){
        juce::ColourGradient beam(ruby.withAlpha(.54f+.38f*open),0,y0,
                                  ruby.withAlpha(0.f),half*sign,y0,false);
        g.setGradientFill(beam);g.drawLine(0,y0,half*sign,y0,1.1f);
    }
    if(show>0.f){
        const float track=3.f+6.f*(1.f-ease((t-.19f)/.36f));
        text(g,"SCALPEL +",{-280.f,6.f,560.f,54.f},48.f,.96f*show,true,track,0,true);
        text(g,"S P I R A L    E T H E R    T E C H",{-230.f,66.f,460.f,16.f},10.f,.65f*show,true,1.2f);
    }
    if(open>0.f){
        juce::ColourGradient light(ice.withAlpha(.18f*open),cx,0,ice.withAlpha(0.f),cx+106.f,0,true);
        g.setGradientFill(light);g.fillRect(pane);
    }
    g.setColour(ice.withAlpha(.08f));
    g.drawRoundedRectangle(pane.reduced(3.f),4.f,.8f);
}
}
