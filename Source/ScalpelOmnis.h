#pragma once
#include "ScalpelVisualDefaults.h"
#include <JuceHeader.h>
#include "ScalpelOmnisModel.h"
#include "ScalpelAnalyzeGlyphs.h"
#include "ScalpelAssets.h"
#include <BinaryData.h>

namespace scalpel::omnis {
inline constexpr int defaultWidth=1344,defaultHeight=786,minWidth=896,minHeight=524,maxWidth=1792,maxHeight=1048;
inline constexpr float referenceScale=1.05f,designWidth=1280,expansion=30.f/referenceScale,designHeight=718.f+expansion;
inline constexpr double editorAspect=224.0/131.0;
inline const juce::Rectangle<float> header{8,8,1264,64},strip{8,80,1264,62},
    analyzer{8,150,1264,296},analyzerInner{16,158,1248,280},viewport{119,165,921,255},
    touchscreen{8,462,1264,250+expansion},touchInner{12,466,1256,242+expansion},content{16,538,1248,166+expansion};
namespace controls {
inline constexpr float labelBaseline=568.142857f,rotaryCentreY=634.142857f,numericBaseline=709.142857f;
inline constexpr int dialTop=569,dialWidth=168,dialHeight=154,textboxTop=122,textboxHeight=31;
inline constexpr float localRotaryY=rotaryCentreY-dialTop,numericOffset=numericBaseline-dialTop-textboxTop;
inline constexpr float powerWidth=143,powerHeight=46,functionWidth=154,functionHeight=47;
inline constexpr float powerOnY=610.142857f,powerOffY=676.142857f,functionTopY=598.142857f,functionBottomY=665.142857f;
inline constexpr float carouselWidth=242.f/referenceScale,carouselHeight=48.f/referenceScale,
    carouselGap=94.f/referenceScale,carouselFont=19.f/referenceScale,carouselLabelFont=12.f/referenceScale,
    carouselArrow=18.f/referenceScale,carouselX=762.f-5.f/referenceScale,
    carouselY=powerOnY-17.f/referenceScale;
inline juce::Rectangle<int> dial(int x){return {x-dialWidth/2,dialTop,dialWidth,dialHeight};}
inline juce::Rectangle<float> power(bool off){return {135-powerWidth*.5f,(off?powerOffY:powerOnY)-powerHeight*.5f,powerWidth,powerHeight};}
// WP-02: one compact independent control in the unused space above ON.
inline juce::Rectangle<float> mute(){return {135-powerWidth*.5f,542.f,powerWidth,32.f};}
inline juce::Rectangle<float> function(int i){return {(i%2?1166.f:991.f)-functionWidth*.5f,(i/2?functionBottomY:functionTopY)-functionHeight*.5f,functionWidth,functionHeight};}
inline juce::Rectangle<float> carousel(bool ratio){return {carouselX-carouselWidth*.5f,carouselY+(ratio?carouselGap:0)-carouselHeight*.5f,carouselWidth,carouselHeight};}
}
struct Layout {
    float scale,ox,oy;
    Layout(int w,int h):scale(std::min(w/designWidth,h/designHeight)),
        ox((w-designWidth*scale)*.5f),oy((h-designHeight*scale)*.5f){}
    juce::AffineTransform transform() const {return juce::AffineTransform::scale(scale).translated(ox,oy);}
    juce::Rectangle<int> physical(juce::Rectangle<float> r) const {return r.transformedBy(transform()).toNearestInt();}
};
// Resolve names once on the message thread. Linux diagnostics explicitly
// report the fallback; production Arial metrics require Windows verification.
inline juce::String face(bool black=false) {
    static const auto names=juce::Font::findAllTypefaceNames();
    for(const auto* n:black?std::array<const char*,3>{"Arial Black","Arial","Helvetica"}:
                              std::array<const char*,3>{"Arial","Helvetica","Liberation Sans"})
        if(names.contains(n,true))return n;
    if(names.contains("Liberation Sans",true))return "Liberation Sans";
    return juce::Font::getDefaultSansSerifFontName();
}
inline juce::Font font(float size,bool bold=false,float tracking=0,bool black=false){
    juce::Font f(juce::FontOptions(face(black),size,bold?juce::Font::bold:juce::Font::plain));
    f.setExtraKerningFactor(tracking/size);return f;
}
inline void text(juce::Graphics& g,const juce::String& s,juce::Rectangle<float> r,
                 float size,float brightness,bool bold=false,float tracking=0,int align=0,bool black=false,float sx=1){
    juce::GlyphArrangement a;a.addLineOfText(font(size,bold,tracking,black),s,0,0);
    auto b=a.getBoundingBox(0,-1,true);const float x=align<0?r.getX():align>0?r.getRight()-b.getWidth()*sx:r.getCentreX()-b.getWidth()*sx*.5f;
    g.setColour(juce::Colours::white.withAlpha(brightness));
    a.draw(g,juce::AffineTransform::scale(sx,1).translated(x-b.getX()*sx,r.getCentreY()-b.getCentreY()));
}
inline void baselineText(juce::Graphics& g,const juce::String& value,juce::Rectangle<float> bounds,
                         float baseline,float size,float brightness,float tracking=1.4f){
    juce::GlyphArrangement a;a.addLineOfText(font(size,false,tracking),value,0,0);
    const auto b=a.getBoundingBox(0,-1,true);g.setColour(juce::Colours::white.withAlpha(brightness));
    a.draw(g,juce::AffineTransform::translation(bounds.getCentreX()-b.getCentreX(),baseline));
}
struct Material {float depth,shadow,absorption,roughness,reflection,edge,curvature,thickness,internal,bevel,parallax;};
inline constexpr Material analyzerMaterial{38,60,50,57,3,38,29,77,73,2,38},
    touchMaterial{14,91,47,64,3,39,17,72,21,39,24},
    chassisMaterial{41,75,30,47,11,42,17,87,77,15,22},
    controlMaterial{44,66,54,61,5,36,12,39,46,0,20};
struct Illumination {float direction=222,ambient=.34f,strength=.43f,temperature=.53f;};
inline constexpr Illumination illumination{};
inline void material(juce::Graphics& g,juce::Rectangle<float> r,const Material& m,float radius){
    // Artistic percentage translation, not a physically calibrated shader.
    g.setColour(juce::Colours::black.withAlpha(m.shadow*.01f));g.fillRoundedRectangle(r,radius);
    auto f=r.reduced(2);const float tone=(.025f+(100-m.absorption)*.00035f)*(.75f+illumination.ambient);
    const auto grey=[](float x){const float t=(illumination.temperature-.5f)*.06f;
        return juce::Colour::fromFloatRGBA(juce::jlimit(0.f,1.f,x+t),x,juce::jlimit(0.f,1.f,x-t),1);};
    juce::ColourGradient base(grey(tone+m.internal*.00055f),f.getX(),f.getY(),
                               grey(tone*.38f),f.getRight(),f.getBottom(),false);
    base.addColour(.30+m.curvature*.003f,grey(tone*.7f));g.setGradientFill(base);g.fillRoundedRectangle(f,radius-1);
    g.setColour(juce::Colours::white.withAlpha(m.edge*.003f));g.drawRoundedRectangle(f,radius-1,.65f+m.bevel*.006f);
    juce::Graphics::ScopedSaveState saved(g);juce::Path clip;clip.addRoundedRectangle(f,radius-1);g.reduceClipRegion(clip);
    // Shared light at 222 degrees; broad diffuse field, no isolated shine stripe.
    const float light=(illumination.direction-180.f)*juce::MathConstants<float>::pi/180.f;
    const float diffuse=1.f+m.roughness*.004f;
    const float opticalOffset=m.parallax*.012f; // Registered static optical offset, not head tracking.
    juce::ColourGradient reflection(juce::Colours::white.withAlpha(m.reflection*.004f*illumination.strength),
        f.getX()-std::cos(light)*f.getWidth()*.2f*diffuse+opticalOffset,f.getY()-std::sin(light)*f.getHeight()*.2f*diffuse+opticalOffset,
        juce::Colours::transparentWhite,f.getRight(),f.getBottom(),true);
    g.setGradientFill(reflection);g.fillRect(f);
    g.setColour(juce::Colours::black.withAlpha(m.depth*.002f));g.drawRoundedRectangle(f.reduced(1),radius-2,.6f+m.thickness*.008f);
}
inline void rotary(juce::Graphics& g,juce::Point<float> c,float radius,double value,bool enabled,bool dragging=false,
                   float liquid=0.f,float mx=0.f,float my=0.f,float time=0.f,bool signedDial=false){
    const float s=radius/RotaryGeometry::outer,dim=enabled?1.f:.32f;
    juce::Graphics::ScopedSaveState saved(g);g.addTransform(juce::AffineTransform::scale(s).translated(c.x,c.y));
    const auto disc=[](float r){return juce::Rectangle<float>(-r,-r,r*2,r*2);};
    const juce::Colour ruby(0xffff3052);
    g.setColour(juce::Colour(0xff06080b));g.fillEllipse(disc(61.f));
    g.setColour(juce::Colour(0xff363b44));g.drawEllipse(disc(60.5f),.75f);
    for(int i=0;i<=60;++i){
        const double u=i/60.;const auto a=angle(u);const float x=float(std::cos(a)),y=float(std::sin(a));
        const bool lit=signedDial?(i==30||(value>.5?u>=.5&&u<=value:u<=.5&&u>=value)):u<=value&&value>0.;
        g.setColour((lit?ruby:juce::Colour(0xff464b55)).withMultipliedAlpha(dim));
        const float inner=i%5==0?52.f:55.8f;
        g.drawLine(x*inner,y*inner,x*60.f,y*60.f,i%5==0?1.5f:.85f);
    }
    juce::ColourGradient metal(juce::Colour(0xff818993),-34,-42,juce::Colour(0xff15181e),30,41,false);
    metal.addColour(.35,juce::Colour(0xff3f444c));metal.addColour(.72,juce::Colour(0xff14171c));
    g.setGradientFill(metal);g.fillEllipse(disc(48.7f));
    g.setColour(juce::Colour(0xff06080c));g.fillEllipse(disc(46.8f));
    {
        juce::Graphics::ScopedSaveState face(g);
        juce::Path clip;clip.addEllipse(disc(45.f));g.reduceClipRegion(clip);
        juce::ColourGradient glass(juce::Colour(0xff30313a),-13,-20,juce::Colour(0xff090b10),22,39,true);
        g.setGradientFill(glass);g.fillEllipse(disc(45.f));
        for(int k=0;k<10;++k){
            g.setColour(juce::Colours::white.withAlpha(.025f*dim));
            g.drawEllipse(disc(8.f+3.7f*k),.45f);
        }
        const float level=juce::jlimit(0.f,1.f,liquid)*dim;
        if(level>.001f){
            const float surface=45.f-90.f*level;
            const auto wave=[&](float x){return surface+mx*x*.012f+my*.15f
                +level*(1.8f*std::sin(x*.19f+time*4.f)+1.1f*std::sin(x*.076f-time*2.f));};
            juce::Path top,body;
            for(int i=-46;i<=46;i+=2){const float x=float(i),y=wave(x);
                if(i==-46){top.startNewSubPath(x,y);body.startNewSubPath(x,y);}
                else{top.lineTo(x,y);body.lineTo(x,y);}}
            body.lineTo(46,46);body.lineTo(-46,46);body.closeSubPath();
            juce::ColourGradient fluid(juce::Colour(0xff76283a),0,surface-3,
                                       juce::Colour(0xff11070d),0,45,false);
            fluid.addColour(.22,juce::Colour(0xff421626));
            g.setGradientFill(fluid);g.fillPath(body);
            {
                juce::Graphics::ScopedSaveState submerged(g);g.reduceClipRegion(body);
                juce::ColourGradient caustic(ruby.withAlpha(.35f*level),mx*.6f+10.f*std::sin(time),surface+10,
                                             ruby.withAlpha(0.f),0,45,true);
                g.setGradientFill(caustic);g.fillEllipse(disc(45.f));
                // Bubbles rise inside the fluid, with no audio-thread particle state.
                for(int i=0;i<28;++i){
                    const float phase=std::fmod(time*(.13f+.026f*(i%7))+float((i*47)%101)*.01f,1.f);
                    const float x=float((i*37)%83-41)+std::sin(phase*6.f+time*.8f+i)*1.4f+mx*.2f*phase;
                    const float y=45.f-phase*(90.f*level+5.f);
                    const float r=.43f+.23f*(i%4);
                    g.setColour(juce::Colour(0xffffa9bb).withAlpha(.16f+.43f*level));
                    g.drawEllipse(x-r,y-r,r*2,r*2,.38f);
                    g.fillEllipse(x-r*.45f,y-r*.5f,.5f,.5f);
                }
            }
            g.setColour(juce::Colour(0xffff819a).withAlpha(.68f*dim));g.strokePath(top,juce::PathStrokeType(.65f));
        }
        juce::ColourGradient reflection(juce::Colours::white.withAlpha(.10f),-30+mx*.6f,-40+my*.6f,
                                        juce::Colours::transparentWhite,22,21,false);
        g.setGradientFill(reflection);g.fillEllipse(-65+mx*.5f,-48+my*.5f,100,39);
    }
    const auto a=angle(value);const float x=float(std::cos(a)),y=float(std::sin(a));
    g.setColour(ruby.withAlpha((dragging?.36f:.19f)*dim));g.drawLine(x*32,y*32,x*43,y*43,5.f);
    g.setColour(juce::Colour(0xfffff3f6).withMultipliedAlpha(dim));g.drawLine(x*32,y*32,x*43,y*43,1.9f);
}
inline const juce::Font& numericFont(){
    static const auto f=font(24,true,1);return f;
}
inline float numericAdvance(){
    static const float a=numericFont().getStringWidthFloat("00")-numericFont().getStringWidthFloat("0");return a;
}
inline float numericCaretX(juce::Rectangle<float> r,int count,int index){
    return r.getCentreX()+40.f-(count-juce::jlimit(0,count,index))*numericAdvance();
}
inline void number(juce::Graphics& g,const juce::String& numeric,const juce::String& unitText,juce::Rectangle<float> r,bool enabled){
    const auto& f=numericFont();const float advance=numericAdvance(),anchor=r.getCentreX()+40.f;
    g.setColour(juce::Colours::white.withAlpha(enabled?.87f:.30f));
    for(int i=0;i<numeric.length();++i){
        juce::GlyphArrangement a;a.addLineOfText(f,numeric.substring(i,i+1),0,0);
        const auto b=a.getBoundingBox(0,-1,true);
        a.draw(g,juce::AffineTransform::translation(anchor-(numeric.length()-i)*advance+(advance-b.getWidth())*.5f-b.getX(),r.getY()+controls::numericOffset));
    }
    juce::GlyphArrangement units;units.addLineOfText(font(10),unitText,anchor+5,r.getY()+controls::numericOffset);units.draw(g);
}
inline void number(juce::Graphics& g,const juce::String& source,juce::Rectangle<float> r,bool enabled){
    number(g,source.retainCharacters("0123456789.+-"),source.removeCharacters("0123456789.+- "),r,enabled);
}
inline bool navigation(const juce::String& t){return t=="BAND MODE"||t=="CARVE"||t=="ANALYZE";}
// Render approved INFERNO and CRYSTAL glyphs. Software-backed images
// avoid retaining native GPU resources across editor/host teardown.
inline const juce::Image& analyzeCommandGlyph(bool heat){
    // IGNIS 04 — INFERNO, Captain approved. Exact selected SVG path,
    // 50-unit coordinate system and 3.3-unit round stroke; no shape fitting.
    static const auto flame=[]{
        juce::Path p;
        p.startNewSubPath(25,3);
        p.cubicTo(39,16,22,24,31,28);
        p.lineTo(37,21);
        p.cubicTo(49,42,31,52,16,45);
        p.cubicTo(1,37,11,24,16,17);
        p.cubicTo(13,28,20,31,20,31);
        p.cubicTo(13,16,27,12,25,3);
        p.closeSubPath();
        juce::Image image(juce::Image::ARGB,256,256,true,juce::SoftwareImageType{});
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(256.f/50.f));
        g.setColour(juce::Colour(0xfff5f5f5));
        g.strokePath(p,juce::PathStrokeType(3.3f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        return image;
    }();
    // CRYOS 03 — CRYSTAL: exact approved sixfold diamond branches
    // and hexagonal core, 3-unit stroke with rounded joins/caps.
    static const auto snow=[]{
        juce::Path arm;
        arm.startNewSubPath(0,-8);
        arm.lineTo(-5,-17);arm.lineTo(0,-24);arm.lineTo(5,-17);
        arm.closeSubPath();
        juce::Path p;
        for(int i=0;i<6;++i)
            p.addPath(arm,juce::AffineTransform::rotation(i*juce::MathConstants<float>::pi/3.f));
        p.startNewSubPath(0,-8);
        p.lineTo(7,-4);p.lineTo(7,4);p.lineTo(0,8);
        p.lineTo(-7,4);p.lineTo(-7,-4);p.closeSubPath();
        juce::Image image(juce::Image::ARGB,256,256,true,juce::SoftwareImageType{});
        juce::Graphics g(image);
        // Fit the approved 25.5-unit outer stroke radius inside the
        // existing icon canvas; leave all OMNIS hit geometry untouched.
        g.addTransform(juce::AffineTransform::scale(256.f/52.f).translated(128.f,128.f));
        g.setColour(juce::Colour(0xfff5f5f5));
        g.strokePath(p,juce::PathStrokeType(3.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        return image;
    }();
    return heat?flame:snow;
}
// CELESTIAL: neutral material only. Original outline, text and glyph are drawn
// by oled after this pass. The existing PLUSH CLACK path remains unchanged.
inline void celestialSurface(juce::Graphics& g,juce::Rectangle<float> r,float radius,
                             CelestialMaterial m,bool selected,bool enabled,double pressure,double confirmation,bool momentary){
    juce::Graphics::ScopedSaveState saved(g);
    juce::Path clip;clip.addRoundedRectangle(r,radius);g.reduceClipRegion(clip);
    const float dim=enabled?1.f:.35f,retain=selected?1.f:m.inactiveRetention;
    const float f=m.finish*retain*dim,e=m.edge*retain*dim,p=(float)unit(pressure)*dim;
    juce::ColourGradient finish(juce::Colour(0xff656565).withAlpha(f),r.getX(),r.getY(),juce::Colour(0xff111111).withAlpha(f),r.getX(),r.getBottom(),false);
    finish.addColour(.11,juce::Colour(0xff363636).withAlpha(f));finish.addColour(.5,juce::Colour(0xff282828).withAlpha(f));finish.addColour(.92,juce::Colour(0xff1c1c1c).withAlpha(f));
    g.setGradientFill(finish);g.fillRect(r);
    g.setColour(juce::Colour(0xffaaaaaa).withAlpha(e));g.fillRect(r.withHeight(.7f));
    g.setColour(juce::Colour(0xff080808).withAlpha(e));g.fillRect(r.withTop(r.getBottom()-1.5f));
    const float signal=m.illumination*dim*(momentary?(float)unit(confirmation):selected?1.f:0.f);
    if(signal>0.f){
        juce::Graphics::ScopedSaveState light(g);
        const auto c=r.getCentre();
        // Elliptical diffuse light, contained in the original housing.
        const float aspect=r.getHeight()/r.getWidth();
        g.addTransform(juce::AffineTransform::scale(1.f,aspect,c.x,c.y));
        juce::ColourGradient glow(juce::Colours::white.withAlpha(signal*.25f),c.x,c.y,
            juce::Colours::transparentWhite,c.x+r.getWidth()*.5f,c.y,true);
        g.setGradientFill(glow);g.fillRect(r.withSizeKeepingCentre(r.getWidth(),r.getWidth()));
    }
    if(p>0.f){
        juce::ColourGradient pressed(juce::Colours::black.withAlpha(.933f*ClackMotion::depth*p),r.getX(),r.getY(),
            juce::Colour(0xffaaaaaa).withAlpha(.30f*ClackMotion::depth*p),r.getX(),r.getBottom(),false);
        pressed.addColour(.18,juce::Colours::black.withAlpha(.533f*ClackMotion::depth*p));pressed.addColour(.60,juce::Colours::transparentBlack);
        g.setGradientFill(pressed);g.fillRect(r);
    }
}
inline void oled(juce::Graphics& g,juce::Button& b,bool over,bool down,double clack=-1.,double confirmation=0.){
    auto r=b.getLocalBounds().toFloat().reduced(.8f);const auto t=b.getButtonText();
    const bool analyze=t=="HEAT MAP"||t=="FREEZE"||t=="RESUME";
    const bool function=t=="MONO"||t=="SOLO"||(t.startsWith("PHASE")||t=="TRACK")||t=="LIMIT"||t=="C1"||t=="C2"||t=="C3"||t=="C4"||t=="PHANTOM"||t=="FUSION"||t=="LIQUID"||t=="MATRIX";
    const bool power=t=="ON"||t=="OFF"||t=="MUTE",graphPower=t=="GRAPH POWER",nav=navigation(t),master=b.getComponentID().startsWith("master-output-");
    const bool active=b.getToggleState()||down;const bool enabled=b.isEnabled();
    const bool reset=t=="RESET",xray=t=="X-RAY";
    if(graphPower||master||reset||xray){
        const auto profile=graphPower?ignition:master?trinity:reset?recall:vision;
        celestialSurface(g,r,(graphPower||master)?8.5f:12.f,profile,b.getToggleState(),enabled,
                         clack>=0.?clack:(down?1.:0.),confirmation,reset);
    }else if(clack>=0.){
        juce::Graphics::ScopedSaveState saved(g);
        juce::Path shape;
        if(nav){const float cut=6;shape.startNewSubPath(r.getX()+cut,r.getY());shape.lineTo(r.getRight(),r.getY());shape.lineTo(r.getRight(),r.getBottom()-cut);shape.lineTo(r.getRight()-cut,r.getBottom());shape.lineTo(r.getX(),r.getBottom());shape.lineTo(r.getX(),r.getY()+cut);shape.closeSubPath();}
        else shape.addRoundedRectangle(r,(power||analyze)?14.67f:12.f);
        g.reduceClipRegion(shape);
        // WP09D.65B: achromatic stops retain the approved material luminance.
        // Equal RGB channels also remain equal after low-alpha premultiply/readback.
        const float f=ClackMotion::finish*(enabled?1.f:.35f),p=(float)unit(clack);
        juce::ColourGradient finish(juce::Colour(0xff777777).withAlpha(f),r.getX(),r.getY(),juce::Colour(0xff151515).withAlpha(f),r.getX(),r.getBottom(),false);
        finish.addColour(.08,juce::Colour(0xff474747).withAlpha(f));finish.addColour(.5,juce::Colour(0xff313131).withAlpha(f));finish.addColour(.94,juce::Colour(0xff272727).withAlpha(f));
        g.setGradientFill(finish);g.fillRect(r);
        juce::ColourGradient pressure(juce::Colours::black.withAlpha(.933f*ClackMotion::depth*p),r.getX(),r.getY(),juce::Colour(0xffaaaaaa).withAlpha(.30f*ClackMotion::depth*p),r.getX(),r.getBottom(),false);
        pressure.addColour(.18,juce::Colours::black.withAlpha(.533f*ClackMotion::depth*p));pressure.addColour(.60,juce::Colours::transparentBlack);
        g.setGradientFill(pressure);g.fillRect(r);
        g.setColour(juce::Colour(0xff090909).withAlpha(ClackMotion::edge*p));g.fillRect(r.withHeight(3.f));
        g.setColour(juce::Colour(0xff787878).withAlpha(ClackMotion::edge*p));g.fillRect(r.withTop(r.getBottom()-1.5f));
    }
    if(nav){
        juce::Path p;const float cut=6;p.startNewSubPath(r.getX()+cut,r.getY());p.lineTo(r.getRight(),r.getY());p.lineTo(r.getRight(),r.getBottom()-cut);p.lineTo(r.getRight()-cut,r.getBottom());p.lineTo(r.getX(),r.getBottom());p.lineTo(r.getX(),r.getY()+cut);p.closeSubPath();
        g.setColour(juce::Colours::white.withAlpha(active?.045f:over?.025f:.008f));g.fillPath(p);
        g.setColour(juce::Colours::white.withAlpha(active?.28f:.07f));g.strokePath(p,juce::PathStrokeType(.75f));
    }else{
        if(active||over){g.setColour(juce::Colours::white.withAlpha(active?.023f:.014f));g.fillRoundedRectangle(r,(power||analyze)?14.67f:(master||graphPower)?8.5f:12.f);}
        g.setColour(juce::Colours::white.withAlpha(!enabled?.025f:active?(power?.06f:master?.47f:.36f):.025f));
        g.drawRoundedRectangle(r,(power||analyze)?14.67f:(master||graphPower)?8.5f:12.f,1.5f);
    }
    const float alpha=!enabled?.12f:active?(power||nav?1.f:master?.88f:.86f):power?.12f:nav?.43f:master?.23f:.33f;
    // RECALL follows the existing confirmation envelope, not a new animation.
    const float labelAlpha=reset&&enabled?alpha+(.86f-alpha)*(float)unit(confirmation):alpha;
    if(t=="GRAPH POWER"){
        const auto c=r.getCentre();juce::Path arc;arc.addCentredArc(c.x,c.y,7,7,0,.65f,juce::MathConstants<float>::twoPi-.65f,true);
        g.setColour(juce::Colours::white.withAlpha(!enabled?.12f:active?.88f:.23f));g.strokePath(arc,juce::PathStrokeType(1.4f));g.drawLine(c.x,c.y-10,c.x,c.y-1,1.4f);return;
    }
    if(analyze){
        // Approved IGNIS 04 INFERNO and CRYOS 03 CRYSTAL.
        // Preserve LAB-129.2 geometry, labels, hit targets and toggle lighting.
        const bool heat=t=="HEAT MAP";
        const juce::Rectangle<float> icon{17.f,r.getCentreY()-13.f,26.f,26.f};
        const float light=!enabled?.10f:active?(heat?.94f:.90f):(heat?.17f:.22f);
        const auto& glyph=analyzeCommandGlyph(heat);
        {
            juce::Graphics::ScopedSaveState saved(g);
            g.setOpacity(light);
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(glyph,icon,juce::RectanglePlacement::centred);
        }
        text(g,heat?"HEAT MAP":"FREEZE",{51.f,r.getY(),r.getWidth()-57.f,r.getHeight()},12,light,true);
    }else text(g,t.startsWith("PHASE")?"PHASE":t,r,nav?20.f:master?10.5f:function?13.f:12.f,labelAlpha,power||nav||master,nav?2.33f:0.f);
    if(b.hasKeyboardFocus(false)){g.setColour(juce::Colours::white.withAlpha(.45f));g.drawRoundedRectangle(r.reduced(2),6,.8f);}
}
// Shared opaque perimeter for fitted rack and editor-owned resize margins.
inline juce::Colour edgeColour(){return juce::Colour(0xff171819);}
inline void chassis(juce::Graphics& g){
    g.fillAll(edgeColour());material(g,{0,0,designWidth,designHeight},chassisMaterial,3);
    material(g,header,chassisMaterial,8);material(g,strip,controlMaterial,12);
    material(g,analyzer,analyzerMaterial,12);material(g,touchscreen,touchMaterial,12);
    material(g,touchInner,touchMaterial,8);
    text(g,"SCALPEL +",{32,8,850,64},45,.75f,true,4,-1,true,1.0148f);
    text(g,"SURGICAL EQUALIZER",{850,8,398,64},18,.88f,true,3,1);
}
}
