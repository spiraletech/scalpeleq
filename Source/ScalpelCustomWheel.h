#pragma once
#include "ScalpelVisualDefaults.h"
// Optional JUCE 8 UI adapter. Not part of the portable executable build.
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Research/SCALPEL_PLUS_2_VISUAL_ENGINE_R01/CustomPickerModel.h"
#include <functional>
namespace scalpel::visual2 {
class CustomWheelComponent final : public juce::Component {
public:
 using Change=std::function<void(unsigned)>;
 CustomWheelComponent(unsigned initial,Change change,std::function<void(bool)> gesture):onChange_(std::move(change)),gesture_(std::move(gesture)),wheel_(juce::Image::RGB,120,120,true){model_.recall(initial);model_.select();setComponentID("analyze-custom-wheel");setSize(164,158);setWantsKeyboardFocus(true);buildWheel();}
 void paint(juce::Graphics& g) override {
  g.fillAll(juce::Colour(0xff141519));g.drawImageAt(wheel_,8,8);
  const float a=model_.hue*2*std::numbers::pi_v<float>,r=model_.saturation*58;
  const float x=68+r*std::cos(a),y=68+r*std::sin(a);
  g.setColour(juce::Colours::white);g.drawEllipse(x-4,y-4,8,8,1.6f);
  auto c=juce::Colour(0xff000000u|model_.selected);g.setGradientFill(juce::ColourGradient(c.withBrightness(1.f),140.f,8.f,juce::Colours::black,140.f,128.f,false));g.fillRoundedRectangle(136,8,14,120,3);
  g.setColour(juce::Colours::white);g.drawHorizontalLine(juce::roundToInt(8+(1-model_.value)*120),133.f,153.f);
  g.setColour(c);g.fillRoundedRectangle(8,136,30,14,3);g.setColour(juce::Colour(0xffbcbfc8));g.setFont(juce::Font(juce::FontOptions(11.f)));g.drawText("RESET",42,134,112,20,juce::Justification::centredRight);
 }
 ~CustomWheelComponent() override {endGesture();}
 void mouseDown(const juce::MouseEvent& e) override {endGesture();if(gesture_){gesture_(true);dragging_=true;}drag_=e.position.y>=133?3:e.position.x>=132?2:1;apply(e.position);}
 void mouseUp(const juce::MouseEvent&) override {endGesture();}
 void endGesture(){if(dragging_){dragging_=false;if(gesture_)gesture_(false);}}
 void mouseDrag(const juce::MouseEvent& e) override {if(dragging_&&drag_!=3)apply(e.position);}
private:
 CustomPickerModel model_;Change onChange_;std::function<void(bool)> gesture_;juce::Image wheel_;int drag_=0;bool dragging_=false;
 void buildWheel(){for(int y=0;y<120;++y)for(int x=0;x<120;++x){float dx=(x+.5f-60)/58,dy=(y+.5f-60)/58;float r=std::hypot(dx,dy);if(r>1){wheel_.setPixelAt(x,y,juce::Colour(0xff141519));continue;}float h=std::atan2(dy,dx)/(2*std::numbers::pi_v<float>);if(h<0)h+=1;wheel_.setPixelAt(x,y,juce::Colour::fromHSV(h,r,1,1));}}
 void apply(juce::Point<float> p){if(drag_==3)model_.recall(scalpel::visualdefaults::factoryCustomRgb);else if(drag_==2)model_.brightness(1-(p.y-8)/120);else model_.wheel((p.x-68)/58,(p.y-68)/58);if(onChange_)onChange_(model_.selected);repaint();}
};
} // namespace
