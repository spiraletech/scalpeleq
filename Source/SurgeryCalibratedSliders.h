#pragma once
#include <JuceHeader.h>
#include "SurgeryKnobCalibration.h"

// Pick the precision at mouse-down so changing modifiers cannot jump the dial.
class SurgeryFineWheelSlider : public juce::Slider {
public:
    SurgeryFineWheelSlider(){setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);}
    int travel(bool fine) const {
        if(getComponentID()=="band-gain-dial")return fine?12000:1200;
        if(getComponentID()=="band-threshold-dial")return fine?1800:900;
        return fine?6000:1200;
    }
    void mouseDown(const juce::MouseEvent& e) override {
        setMouseDragSensitivity(travel(e.mods.isShiftDown()));
        juce::Slider::mouseDown(e);
    }
    void mouseWheelMove(const juce::MouseEvent& event,const juce::MouseWheelDetails& wheel) override {
        auto adjusted=wheel;
        const bool fine=event.mods.isShiftDown();
        const float scale=getComponentID()=="band-gain-dial"?(fine?.003f:.04f):(fine?.025f:.20f);
        adjusted.deltaX*=scale;adjusted.deltaY*=scale;
        juce::Slider::mouseWheelMove(event,adjusted);
    }
};
class SurgeryThresholdSlider final : public SurgeryFineWheelSlider {
public:
    double proportionOfLengthToValue(double p) override {return surgery::calibration::thresholdFromPosition(p);}
    double valueToProportionOfLength(double db) override {return surgery::calibration::thresholdPosition(db);}
};
