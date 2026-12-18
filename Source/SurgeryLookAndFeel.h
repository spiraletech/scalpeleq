#include "ScalpelAnalyzeGlyphs.h"
#pragma once
// SCALPEL EQ: blue-black carbon polymer hardware, NO exterior tick marks.
// Vector components stay crisp at high DPI and every knob points to a real
// APVTS value; the signed indicator is inside the ivory dial face.
#include <JuceHeader.h>
#include <BinaryData.h>
#include "ScalpelAssets.h"
#include <cmath>
#include "OnyxRackSkin.h"
#include "ScalpelMaterials.h"
#include "ScalpelFinish.h"
#include "ScalpelOmnis.h"
// The custom readout is also the editable surface. Native TextEditor still
// owns keyboard input, clipboard, selection, undo, focus and host commit.
class OmnisNumberEntry final : public juce::TextEditor, private juce::Timer {
    juce::String original_,initialNumeric_,suffix_,unit_,lastText_;
    int lastCaret_=-1,dragAnchor_=0;
    double blinkStart_=0.;
    bool caretOn_=true;
    int visualCaret() const {
        const auto selection=getHighlightedRegion();
        return selection.isEmpty()?getCaretPosition():selection.getStart();
    }
    int characterAt(float x) const {
        const int n=getTotalNumChars();
        const float left=scalpel::omnis::numericCaretX(getLocalBounds().toFloat(),n,0);
        return juce::jlimit(0,n,juce::roundToInt((x-left)/scalpel::omnis::numericAdvance()));
    }
    void resetBlink(){
        blinkStart_=juce::Time::getMillisecondCounterHiRes();caretOn_=true;repaint();
    }
    void timerCallback() override {
        const auto current=getText();const int pos=visualCaret();
        if(current!=lastText_||pos!=lastCaret_){
            lastText_=current;lastCaret_=pos;resetBlink();return;
        }
        const bool on=std::fmod(juce::Time::getMillisecondCounterHiRes()-blinkStart_,1000.)<500.;
        if(on!=caretOn_){caretOn_=on;repaint();}
    }
    static bool validDecimal(const juce::String& text){
        bool digit=false,dot=false;
        for(int i=0;i<text.length();++i){
            const auto ch=text[i];
            if(ch>='0'&&ch<='9'){digit=true;continue;}
            if(ch=='.'&&!dot){dot=true;continue;}
            if((ch=='+'||ch=='-')&&i==0)continue;
            return false;
        }
        return digit;
    }
public:
    OmnisNumberEntry(){
        setComponentID("scalpel-direct-entry");
        setOpaque(false);
        setMultiLine(false);setReturnKeyStartsNewLine(false);
        setScrollbarsShown(false);setPopupMenuEnabled(false);
        setCaretVisible(false);
        setColour(juce::TextEditor::textColourId,juce::Colours::transparentBlack);
        setColour(juce::TextEditor::backgroundColourId,juce::Colours::transparentBlack);
        setColour(juce::TextEditor::highlightColourId,juce::Colours::transparentBlack);
        setColour(juce::TextEditor::highlightedTextColourId,juce::Colours::transparentBlack);
        setColour(juce::TextEditor::outlineColourId,juce::Colours::transparentBlack);
        setColour(juce::TextEditor::focusedOutlineColourId,juce::Colours::transparentBlack);
        setBorder(juce::BorderSize<int>(0));setIndents(0,0);
        applyFontToAllText(scalpel::omnis::numericFont());
    }
    void begin(const juce::String& source){
        original_=source;
        initialNumeric_=source.retainCharacters("0123456789.+-");
        suffix_=source.removeCharacters("0123456789.+-");
        unit_=suffix_.removeCharacters(" ");
        setText(initialNumeric_,false);
        setInputRestrictions(10,"0123456789.+-");
        // Invisible replacement selection: first key replaces the value;
        // the only focus indication is the caret before the first character.
        selectAll();lastText_=getText();lastCaret_=visualCaret();
        resetBlink();startTimerHz(30);
    }
    void finish(){
        stopTimer();
        const auto typed=getText();
        // No-op and invalid/partial input must not quantize, reset or move a dial.
        setText(typed==initialNumeric_||!validDecimal(typed)?original_:typed+suffix_,false);
    }
    void paint(juce::Graphics&) override {}
    void paintOverChildren(juce::Graphics& g) override {
        const auto r=getLocalBounds().toFloat();
        const auto n=getText().retainCharacters("0123456789.+-");
        scalpel::omnis::number(g,n,unit_,r,isEnabled());
        if(caretOn_){
            const float x=scalpel::omnis::numericCaretX(r,n.length(),visualCaret())-.75f;
            const float y=r.getY()+scalpel::omnis::controls::numericOffset;
            g.setColour(juce::Colours::white.withAlpha(.87f));
            g.fillRect(x,y-18.f,1.f,21.f);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if(e.mods.isPopupMenu())return;
        juce::TextEditor::mouseDown(e);
        const int p=characterAt(e.position.x);
        dragAnchor_=e.mods.isShiftDown()?getCaretPosition():p;
        if(e.mods.isShiftDown())setHighlightedRegion({std::min(dragAnchor_,p),std::max(dragAnchor_,p)});
        else setCaretPosition(p);
        resetBlink();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(e.mods.isPopupMenu())return;
        const int p=characterAt(e.position.x);
        setHighlightedRegion({std::min(dragAnchor_,p),std::max(dragAnchor_,p)});
        resetBlink();
    }
    void mouseUp(const juce::MouseEvent& e) override {juce::TextEditor::mouseUp(e);}
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if(!e.mods.isPopupMenu()){selectAll();resetBlink();}
    }
};
class OmnisNumberLabel final : public juce::Label {
    void releaseEntryModality(){
        if(isBeingEdited()&&isCurrentlyModal(false))exitModalState(0);
    }
protected:
    juce::TextEditor* createEditorComponent() override {return new OmnisNumberEntry();}
    void editorShown(juce::TextEditor* editor) override {
        static_cast<OmnisNumberEntry*>(editor)->begin(getText());
        juce::Label::editorShown(editor);
        // JUCE 8 Label::showEditor enters a modal state AFTER this hook.
        // Release it on the next message for programmatic/accessibility entry;
        // pointer and tab paths release synchronously below.
        juce::Component::SafePointer<OmnisNumberLabel> safe(this);
        juce::MessageManager::callAsync([safe]{if(safe!=nullptr)safe->releaseEntryModality();});
    }
    void editorAboutToBeHidden(juce::TextEditor* editor) override {
        static_cast<OmnisNumberEntry*>(editor)->finish();
        juce::Label::editorAboutToBeHidden(editor);
    }
public:
    void mouseUp(const juce::MouseEvent& e) override {
        juce::Label::mouseUp(e);releaseEntryModality();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        juce::Label::mouseDoubleClick(e);releaseEntryModality();
    }
    void focusGained(juce::Component::FocusChangeType cause) override {
        juce::Label::focusGained(cause);releaseEntryModality();
    }
    // Native Label updates its value BEFORE editorAboutToBeHidden on Return.
    // Route Return/focus loss through hideEditor(false) instead, restoring
    // units and validating partial input before the slider sees the value.
    void textEditorReturnKeyPressed(juce::TextEditor&) override {hideEditor(false);}
    void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails&) override {}
};
class SurgeryLookAndFeel final : public juce::LookAndFeel_V4 {
    bool finish_=false,omnis_=false;
    float liquid_=0.f,motionX_=0.f,motionY_=0.f,time_=0.f;
public:
    void setDialMaterial(float level,float x,float y,float time) noexcept {
        liquid_=level;motionX_=x;motionY_=y;time_=time;
    }
    void setOmnisEnabled(bool enabled){omnis_=enabled;setFinishEnabled(finish_);}
    juce::Font getLabelFont(juce::Label& label) override {
        if(!omnis_)return juce::LookAndFeel_V4::getLabelFont(label);
        return scalpel::omnis::font(dynamic_cast<juce::Slider*>(label.getParentComponent())?24.f:12.f);
    }
    juce::Font getSliderPopupFont(juce::Slider& slider) override {
        return omnis_?scalpel::omnis::font(12):juce::LookAndFeel_V4::getSliderPopupFont(slider);
    }
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        if(!omnis_)return juce::LookAndFeel_V4::createSliderTextBox(slider);
        auto* label=new OmnisNumberLabel();
        label->setJustificationType(juce::Justification::centred);
        label->setKeyboardType(juce::TextInputTarget::decimalKeyboard);
        return label;
    }
    void fillTextEditorBackground(juce::Graphics& g,int w,int h,juce::TextEditor& e) override {
        if(e.getComponentID()!="scalpel-direct-entry")juce::LookAndFeel_V4::fillTextEditorBackground(g,w,h,e);
    }
    void drawTextEditorOutline(juce::Graphics& g,int w,int h,juce::TextEditor& e) override {
        if(e.getComponentID()!="scalpel-direct-entry")juce::LookAndFeel_V4::drawTextEditorOutline(g,w,h,e);
    }
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override {
        if(!omnis_)return juce::LookAndFeel_V4::getSliderLayout(slider);
        juce::Slider::SliderLayout l;l.sliderBounds={0,0,slider.getWidth(),130};
        l.textBoxBounds={0,scalpel::omnis::controls::textboxTop,slider.getWidth(),scalpel::omnis::controls::textboxHeight};return l;
    }
    void setFinishEnabled(bool enabled){
        finish_=enabled;
        if(omnis_){
            setColour(juce::PopupMenu::backgroundColourId,scalpel::finish::chassis);
            setColour(juce::PopupMenu::textColourId,scalpel::finish::text);
            setColour(juce::PopupMenu::highlightedBackgroundColourId,scalpel::finish::graphite);
            setColour(juce::PopupMenu::highlightedTextColourId,scalpel::finish::ice);
            setColour(juce::PopupMenu::headerTextColourId,scalpel::finish::silver);
            return;
        }
        setColour(juce::PopupMenu::backgroundColourId,enabled?scalpel::finish::faceplate:juce::Colour(0xff0b141d));
        setColour(juce::PopupMenu::textColourId,enabled?scalpel::finish::text:juce::Colour(0xffedf5ff));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,enabled?juce::Colour(0xff4a4946):juce::Colour(0xff244866));
        setColour(juce::PopupMenu::highlightedTextColourId,enabled?scalpel::finish::ice:juce::Colour(0xfff5fbff));
    }
    SurgeryLookAndFeel(){
        setColour(juce::PopupMenu::backgroundColourId,juce::Colour(0xff0b141d));
        setColour(juce::PopupMenu::textColourId,juce::Colour(0xffedf5ff));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour(0xff244866));
        setColour(juce::PopupMenu::highlightedTextColourId,juce::Colour(0xfff5fbff));
        setColour(juce::ComboBox::textColourId,juce::Colour(0xffedf5ff));
    }
    juce::Font getComboBoxFont(juce::ComboBox&) override {if(omnis_)return scalpel::omnis::font(scalpel::omnis::controls::carouselFont);return juce::Font(juce::FontOptions("Segoe UI",16.0f,juce::Font::plain));}
    juce::Font getPopupMenuFont() override {if(omnis_)return scalpel::omnis::font(13);return juce::Font(juce::FontOptions("Segoe UI",13.0f,juce::Font::plain));}
    void positionComboBoxText(juce::ComboBox& box,juce::Label& label) override {
        if(omnis_){label.setBounds(32,0,juce::jmax(0,box.getWidth()-64),box.getHeight());label.setJustificationType(juce::Justification::centred);return;}
        if(finish_){
            label.setBounds(42,0,juce::jmax(0,box.getWidth()-84),box.getHeight());
            label.setFont(scalpel::finish::font(19.f,false));
            label.setJustificationType(juce::Justification::centred);
        }else{
            label.setBounds(12,-2,juce::jmax(0,box.getWidth()-38),box.getHeight()-2);
            label.setFont(getComboBoxFont(box));
            label.setJustificationType(juce::Justification::centredLeft);
        }
    }
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box,juce::Label&) override {
        // Target component carries host DPI and our uniform editor transform.
        // No item-to-align: JUCE can place the complete list below, then fall
        // back above/clamp to its display work area when space is insufficient.
        return juce::PopupMenu::Options().withTargetComponent(&box)
            .withMinimumWidth(box.getWidth()).withMaximumNumColumns(1)
            .withStandardItemHeight(28).withInitiallySelectedItem(box.getSelectedId())
            .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards);
    }
    bool shouldPopupMenuScaleWithTargetComponent(const juce::PopupMenu::Options&) override {return true;}
    void getIdealPopupMenuItemSize(const juce::String& text,bool separator,int standardHeight,int& idealWidth,int& idealHeight) override {
        juce::LookAndFeel_V4::getIdealPopupMenuItemSize(text,separator,standardHeight,idealWidth,idealHeight);
        if(!separator&&carveGlyphIndex(text)>=0)idealWidth+=38;
    }
    static int carveGlyphIndex(const juce::String& text) noexcept {
        static constexpr const char* names[]{"Bell","Low Shelf","Low Cut","High Shelf","High Cut","Notch","Band Pass","Tilt Shelf","Flat Tilt","All Pass"};
        for(int i=0;i<10;++i)if(text==names[i])return i;
        return -1;
    }
    void drawPopupMenuItem(juce::Graphics& g,const juce::Rectangle<int>& area,bool separator,bool active,
                          bool highlighted,bool ticked,bool submenu,const juce::String& text,
                          const juce::String& shortcut,const juce::Drawable* icon,const juce::Colour* colour) override {
        const int type=separator?-1:carveGlyphIndex(text);
        // Spaces reserve the trailing vector symbol region without relying on
        // the host font having a particular Unicode EQ glyph.
        const auto label=type>=0?text+"       ":text;
        juce::LookAndFeel_V4::drawPopupMenuItem(g,area,separator,active,highlighted||ticked,ticked,submenu,label,shortcut,icon,colour);
        if(type>=0){
            juce::Path p;
            switch(type){
              case 0:p.startNewSubPath(0,8);p.cubicTo(9,8,7,1,12,1);p.cubicTo(17,1,15,8,24,8);break;
              case 1:p.startNewSubPath(0,2);p.lineTo(6,2);p.cubicTo(12,2,12,8,18,8);p.lineTo(24,8);break;
              case 2:p.startNewSubPath(0,15);p.cubicTo(8,15,7,2,14,2);p.lineTo(24,2);break;
              case 3:p.startNewSubPath(0,8);p.lineTo(6,8);p.cubicTo(12,8,12,2,18,2);p.lineTo(24,2);break;
              case 4:p.startNewSubPath(0,2);p.lineTo(10,2);p.cubicTo(17,2,16,15,24,15);break;
              case 5:p.startNewSubPath(0,2);p.cubicTo(8,2,9,2,12,15);p.cubicTo(15,2,16,2,24,2);break;
              case 6:p.startNewSubPath(0,15);p.cubicTo(7,15,6,2,12,2);p.cubicTo(18,2,17,15,24,15);break;
              case 7:p.startNewSubPath(0,14);p.lineTo(5,14);p.cubicTo(13,14,11,2,19,2);p.lineTo(24,2);break;
              case 8:p.startNewSubPath(0,15);p.lineTo(24,2);break;
              case 9:p.startNewSubPath(0,8);p.lineTo(24,8);p.startNewSubPath(9,4);p.cubicTo(17,0,18,16,9,12);break;
            }
            p.applyTransform(juce::AffineTransform::translation((float)area.getRight()-33.f,(float)area.getCentreY()-8.f));
            g.setColour((ticked?scalpel::finish::ice:juce::Colour(0xffb3bcc4)).withAlpha(active?.95f:.35f));
            g.strokePath(p,juce::PathStrokeType(1.4f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
        if(ticked&&!separator){g.setColour(finish_?scalpel::finish::ice:juce::Colour(0xffdd745a));g.fillRect(area.getX()+2,area.getY()+4,2,area.getHeight()-8);}
    }
    void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float position,
                          float start,float end,juce::Slider& slider) override {
        if(omnis_){scalpel::omnis::rotary(g,{x+w*.5f,y+scalpel::omnis::controls::localRotaryY},scalpel::omnis::RotaryGeometry::outer,position,slider.isEnabled(),slider.isMouseButtonDown(),liquid_,motionX_,motionY_,time_,slider.getComponentID()=="band-gain-dial"||slider.getComponentID()=="band-threshold-dial"||slider.getComponentID()=="carve-gain-dial");return;}
        if(finish_){scalpel::finish::knob(g,x,y,w,h,position,start,end,slider);return;}
        const float cx=x+w*.5f,cy=y+h*.46f;
        const float radius=juce::jlimit(14.f,44.f,.48f*(float)std::min(w,h));
        const float angle=start+position*(end-start);
        const auto face=juce::Rectangle<float>(cx-radius,cy-radius,2*radius,2*radius);

        // One machined bezel, one dial face and one precise indicator. Keeping
        // the geometry vector-native removes the stacked/rasterized "AI knob"
        // look and remains sharp at every host DPI.
        g.setColour(juce::Colour(0xff02070b).withAlpha(.55f));
        g.fillEllipse(face.translated(1.5f,3.0f).expanded(1.5f));
        juce::ColourGradient bezel(juce::Colour(0xff858e96),cx-radius,cy-radius,
                                   juce::Colour(0xff050a0f),cx+radius,cy+radius,false);
        g.setGradientFill(bezel);g.fillEllipse(face.expanded(1.4f));
        g.setColour(juce::Colour(0xff0b0908));g.fillEllipse(face);
        juce::ColourGradient dial(juce::Colour(0xff202328),cx-radius*.45f,cy-radius,
                                  juce::Colour(0xff05090e),cx+radius*.55f,cy+radius,false);
        g.setGradientFill(dial);g.fillEllipse(face.reduced(4.5f));
        for(int ring=1;ring<18;++ring){
            g.setColour(juce::Colours::white.withAlpha(.018f));
            g.drawEllipse(face.reduced(5.0f+ring*1.5f),.35f);
        }
        g.setColour(juce::Colour(0xff99b9cf).withAlpha(.58f));
        g.drawEllipse(face.reduced(4.5f),.85f);

        juce::Path track;
        track.addCentredArc(cx,cy,radius+3.0f,radius+3.0f,0.0f,start,end,true);
        g.setColour(juce::Colour(0xff5c7890).withAlpha(.64f));
        g.strokePath(track,juce::PathStrokeType(2.0f));

        const auto& range=slider.getNormalisableRange();
        const float home=juce::jlimit(0.0f,1.0f,(float)range.convertTo0to1(slider.getDoubleClickReturnValue()));
        const float homeAngle=start+home*(end-start);
        if(std::abs(position-home)>.002f){
            juce::Path activeArc;
            activeArc.addCentredArc(cx,cy,radius+3.0f,radius+3.0f,0.0f,
                                    std::min(homeAngle,angle),std::max(homeAngle,angle),true);
            g.setColour(juce::Colour(0xff8fdcff).withAlpha(.16f));
            g.strokePath(activeArc,juce::PathStrokeType(5.0f));
            g.setColour(juce::Colour(0xff8fdcff));
            g.strokePath(activeArc,juce::PathStrokeType(2.4f));
        }

        juce::Path pointer;
        pointer.addRoundedRectangle(cx-1.5f,cy-radius+10.0f,3.0f,radius*.43f,1.5f);
        pointer.applyTransform(juce::AffineTransform::rotation(angle,cx,cy));
        g.setColour(juce::Colour(0xff8fdcff).withAlpha(.17f));
        g.strokePath(pointer,juce::PathStrokeType(4.0f));
        g.setColour(juce::Colour(0xffd2f5ff));g.fillPath(pointer);
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& button,
                              const juce::Colour&,bool over,bool down) override {
        if(omnis_){scalpel::omnis::oled(g,button,over,down);return;}
        const auto r=button.getLocalBounds().toFloat().reduced(1.5f);
        const bool active=button.getToggleState()||down;
        const bool xray=button.getButtonText()=="X-RAY";
        const bool reset=button.getButtonText()=="RESET";
        const bool deckSwitch=button.getButtonText()=="ON"||button.getButtonText()=="OFF";
        const bool actionSwitch=button.getButtonText()=="MONO"||button.getButtonText()=="SOLO"||
            button.getButtonText().startsWith("PHASE")||button.getButtonText()=="LIMIT";
        const bool carveSelector=button.getButtonText()=="C1"||button.getButtonText()=="C2"||
            button.getButtonText()=="C3"||button.getButtonText()=="C4";
        const bool depressed=active&&(deckSwitch||actionSwitch);
        const bool snow=button.getButtonText()=="FREEZE"||button.getButtonText()=="RESUME";
        const bool heat=button.getButtonText().startsWith("SONAR ")||button.getButtonText()=="HEAT MAP";
        const auto text=button.getButtonText();
        const bool bandSelector=text.startsWith("BAND ");
        const bool pageTab=text=="BAND MODE"||text=="CARVE"||text=="ANALYZE";
        if(button.getComponentID().startsWith("master-output-")){
            using A=scalpel::formidable::Art;
            const auto face=!button.isEnabled()?A::master_disabled:down?A::master_pressed:
                button.getToggleState()?A::master_selected:over?A::master_hover:A::master_idle;
            scalpel::formidable::draw(g,face,r);
            if(button.hasKeyboardFocus(false)){
                g.setColour(scalpel::finish::text.withAlpha(.8f));
                g.drawRoundedRectangle(r.reduced(.5f),4.f,1.f);
            }
            return;
        }
        if(finish_){
            if(snow||heat){
                using A=scalpel::formidable::Art;
                const auto art=heat?A::heat_map_flame_command_1087:A::freeze_snowflake_command_1087;
                const auto& glyph=scalpel::formidable::image(art);
                // B — COMMAND: the asset canvas is tight and intentionally
                // fixed at 64 logical px, producing a measured 56 px visible
                // symbol. Button bounds remain generous touch targets but no
                // longer determine the apparent size of the OLED glyph.
                const float canvas=juce::jmin(64.0f,std::min(r.getWidth(),r.getHeight())-4.0f);
                const auto target=juce::Rectangle<float>{r.getCentreX()-canvas*.5f,
                    r.getCentreY()-canvas*.5f,canvas,canvas};
                juce::Graphics::ScopedSaveState saved(g);
                g.setOpacity(active?1.f:over?.78f:.55f);
                g.drawImage(glyph,target,juce::RectanglePlacement::centred);
                return;
            }
            if(pageTab){
                const int column=text=="BAND MODE"?0:text=="CARVE"?1:2;
                scalpel::finish::drawPageOrBandKey(g,r,button,column,true,over,down);
                return;
            }
            if(deckSwitch){
                if(over){g.setColour(juce::Colours::white.withAlpha(.035f));g.fillRoundedRectangle(r,6.f);}
                return;
            }
            if(const int band=scalpel::finish::bandKeyIndex(text);band>=0){
                scalpel::finish::drawPageOrBandKey(g,r,button,band,false,over,down);
                const auto warning=button.findColour(juce::TextButton::buttonColourId);
                if(warning.getRed()>180&&warning.getGreen()<65&&warning.getBlue()<65){
                    g.setColour(juce::Colour(0xffed1919).withAlpha(.28f+warning.getFloatAlpha()*.62f));
                    g.drawRoundedRectangle(r.reduced(2),3,1.2f);
                }
                return;
            }
            if(actionSwitch||carveSelector){
                if(over){g.setColour(juce::Colours::white.withAlpha(.035f));g.fillRoundedRectangle(r,6.f);}
                return;
            }
            if(reset){
                using A=scalpel::formidable::Art;
                scalpel::formidable::draw(g,down?A::command_pressed:over?A::command_hover:A::command_idle,r);
                return;
            }
            if(xray){
                using A=scalpel::formidable::Art;
                scalpel::formidable::draw(g,A::xray_face_10842,r);
                const float side=34.f*r.getHeight()/81.f;
                const juce::Rectangle<float> lamp{r.getX()+17.f*r.getWidth()/244.f,
                    r.getY()+25.f*r.getHeight()/81.f,side,side};
                scalpel::formidable::draw(g,button.getToggleState()?A::xray_lamp_on_10842:A::xray_lamp_off_10842,lamp);
                if(over){g.setColour(juce::Colours::white.withAlpha(.035f));g.fillRoundedRectangle(r.reduced(3),5);}
                return;
            }
        }
        if(pageTab){
            const bool selected=button.getToggleState();
            g.setColour(juce::Colour(0xff02070b).withAlpha(.96f));
            g.fillRoundedRectangle(r.translated(0,2.0f).expanded(1.0f),5.0f);
            juce::ColourGradient face(selected?juce::Colour(0xff12212c):juce::Colour(0xff101b24),
                                      0,r.getY(),selected?juce::Colour(0xff070c11):juce::Colour(0xff0b141d),
                                      0,r.getBottom(),false);
            g.setGradientFill(face);g.fillRoundedRectangle(r,5.0f);
            g.setColour(juce::Colour(selected?0xff4a7895:0xff2c4a5d));
            g.drawRoundedRectangle(r.reduced(.8f),4.4f,1.0f);
            if(selected){
                g.setColour(juce::Colour(0xff8fdcff).withAlpha(.20f));
                g.fillRoundedRectangle({r.getX()+23,r.getBottom()-9,r.getWidth()-46,9},4.5f);
                g.setColour(juce::Colour(0xffbcefff));
                g.fillRoundedRectangle({r.getX()+25,r.getBottom()-7,r.getWidth()-50,5},2.5f);
            }
            return;
        }
        if(reset){
            // RESET belongs to the analyzer's carbon instrument bay. Keep the
            // same copper/ivory machining language without a stray pale key.
            g.setColour(juce::Colour(0xff020405).withAlpha(.85f));
            g.fillRoundedRectangle(r.translated(0,2.0f).expanded(1.0f),4.0f);
            juce::ColourGradient carbon(juce::Colour(0xff30363b),r.getX(),r.getY(),
                                        juce::Colour(0xff06090c),r.getRight(),r.getBottom(),false);
            carbon.addColour(.48,juce::Colour(0xff141a1f));
            g.setGradientFill(carbon);g.fillRoundedRectangle(r,3.5f);
            g.saveState();
            g.reduceClipRegion(r.reduced(1.0f).toNearestInt());
            g.setColour(juce::Colours::white.withAlpha(.025f));
            for(float x=r.getX()-r.getHeight();x<r.getRight();x+=7.0f)
                g.drawLine(x,r.getBottom(),x+r.getHeight(),r.getY(),.65f);
            g.restoreState();
            g.setColour(juce::Colour(0xff8a969e));
            g.drawRoundedRectangle(r,3.5f,1.0f);
            g.setColour(juce::Colour(0xffffead4).withAlpha(.16f));
            g.drawLine(r.getX()+5.0f,r.getY()+2.0f,r.getRight()-5.0f,r.getY()+2.0f,.8f);
            if(over){
                g.setColour(juce::Colours::white.withAlpha(.055f));
                g.fillRoundedRectangle(r.reduced(1.5f),2.5f);
            }
            return;
        }
        if(bandSelector||actionSwitch||carveSelector){
            scalpel::materials::hardware(g,r,button.getToggleState());
            return;
        }
        if(snow||heat){
            // ANALYZE uses scalable console switches, not pale raster tiles.
            // The reference hierarchy is a dark recessed face, machined ivory
            // bezel and a restrained orange lamp only for an active HEAT MAP.
            const float side=std::min(r.getWidth(),r.getHeight())-14.0f;
            const auto tile=juce::Rectangle<float>(r.getCentreX()-side*.5f,
                                                   r.getCentreY()-side*.5f,
                                                   side,side);
            juce::Path tileShadow;tileShadow.addRoundedRectangle(tile,7.f);
            juce::DropShadow(juce::Colours::black.withAlpha(.28f),3,{0,1}).drawForPath(g,tileShadow);
            if(heat&&active){
                g.setColour(juce::Colour(0xffffa34a).withAlpha(.06f));
                g.drawRoundedRectangle(tile.expanded(4.0f),9.0f,2.0f);
                g.setColour(finish_?scalpel::finish::accent:juce::Colour(0xffff8500));
                g.drawRoundedRectangle(tile.expanded(2.0f),8.5f,2.3f);
            }
            if(!heat&&active){
                // FREEZE uses the same restrained active-state treatment as
                // the approved render: an ice-blue edge, never a warm lamp.
                g.setColour(juce::Colour(0xff8fdcff).withAlpha(.18f));
                g.drawRoundedRectangle(tile.expanded(5.0f),10.0f,7.0f);
                g.setColour(juce::Colour(0xffbfeeff));
                g.drawRoundedRectangle(tile.expanded(2.0f),8.5f,2.0f);
            }
            juce::ColourGradient bezel(finish_?scalpel::finish::silver:juce::Colour(0xffe2e4e6),tile.getX(),tile.getY(),
                                       finish_?scalpel::finish::titanium.darker(.4f):juce::Colour(0xff51585f),tile.getRight(),tile.getBottom(),false);
            g.setGradientFill(bezel);g.fillRoundedRectangle(tile,7.0f);
            const auto face=tile.reduced(5.0f);
            juce::ColourGradient darkFace(finish_?scalpel::finish::graphite:juce::Colour(0xff35302c),face.getX(),face.getY(),
                                          juce::Colour(finish_?0xff060a0e:0xff0b0908),face.getRight(),face.getBottom(),false);
            g.setGradientFill(darkFace);g.fillRoundedRectangle(face,5.0f);
            g.setColour((finish_?scalpel::finish::silver:juce::Colour(0xfffff0dc)).withAlpha(.34f));
            g.drawRoundedRectangle(face.reduced(.7f),4.5f,1.0f);
            if(!heat&&active){
                // Keep enough continuous ice-blue surface for the active
                // state to remain visible at native and downsampled sizes.
                g.setColour(juce::Colour(0xff8fdcff).withAlpha(.95f));
                g.drawRoundedRectangle(face.reduced(1.2f),4.5f,3.2f);
            }
            g.setColour(juce::Colour(0xff080605));
            g.drawRoundedRectangle(tile,7.0f,1.2f);

            // Exact supplied flame/snowflake contours, cached once and fitted
            // proportionally inside the shared mechanical switch shell.
            const auto& glyph=heat?scalpel::analyzeGlyphs::flame():scalpel::analyzeGlyphs::snowflake();
            const auto glyphArea=face.reduced(face.getWidth()*.20f,face.getHeight()*.18f);
            const auto transform=glyph.getTransformToScaleToFit(glyphArea,true);
            g.setColour(juce::Colour(0xff090706));
            g.fillPath(glyph,transform.followedBy(juce::AffineTransform::translation(.6f,.8f)));
            g.setColour(heat?juce::Colour(active?0xffd78e46:0xff987049):juce::Colour(active?0xffbfeeff:0xffa6cada));
            g.fillPath(glyph,transform);
            return;
        }
        // Answering-machine ON/OFF switches really sink into a dark well when
        // selected. The red pilot illuminates ONLY that active switch; the
        // opposite switch stays the same raised powder-ivory as the mockup.
        g.setColour(juce::Colour(0xff02070b).withAlpha(.93f));
        g.fillRoundedRectangle(r.translated(0,2.f).expanded(1.2f),3.f);
        g.setColour(juce::Colour(0xff3c5668));
        g.drawRoundedRectangle(r.expanded(.5f),3.5f,1.2f);
        // ON/OFF are the same dark graphite hardware in every state. State is
        // carried by the text/edge treatment, never by swapping the body.
        juce::ColourGradient plastic(
            xray?juce::Colour(active?0xff4b0908:0xff18232d):
                juce::Colour(deckSwitch?0xff18242d:depressed?0xff101a23:active?0xff18242d:0xff202e38),
            r.getX(),r.getY()+1.f,
            xray?juce::Colour(active?0xff150404:0xff581613):
                juce::Colour(deckSwitch?0xff080d12:depressed?0xff090d12:active?0xff101920:0xff0d151c),
            r.getX(),r.getBottom(),false);
        plastic.addColour(.18,xray?juce::Colour(0xff681c15):
            depressed?juce::Colour(0xff16232d):deckSwitch?juce::Colour(0xff1b2a34):juce::Colour(0xff263742));
        g.setGradientFill(plastic);g.fillRoundedRectangle(r.reduced(1.f),2.5f);
        g.setColour(juce::Colour(xray?0xffbd4d3c:0xffe6f5ff).withAlpha(active?.34f:.91f));
        g.drawLine(r.getX()+4,r.getY()+2,r.getRight()-4,r.getY()+2,.9f);
        if(deckSwitch){
            g.setColour(active?juce::Colour(0xff8fdcff):juce::Colour(0xff3c5668));
            g.drawRoundedRectangle(r.reduced(1.1f),2.6f,active?1.35f:.8f);
            if(button.getToggleState()){
                const auto lamp=juce::Rectangle<float>(r.getCentreX()-17,r.getY()+5,34,4);
                g.setColour(juce::Colour(0xff8fdcff).withAlpha(.20f));
                g.fillRoundedRectangle(lamp.expanded(3,2),3);
                g.setColour(juce::Colour(0xffccf5ff));g.fillRoundedRectangle(lamp,2);
            }
        }
        g.setColour(juce::Colour(0xff45657c).withAlpha(.5f));
        g.drawRoundedRectangle(r.reduced(1.f),2.5f,.7f);
        if(xray){
            const float lamp=r.getHeight()*.14f;
            g.setColour(active?juce::Colour(0xffff4127):juce::Colour(0xff7a1e16));
            g.fillEllipse(r.getX()+8,r.getCentreY()-lamp,lamp*2,lamp*2);
            if(active){g.setColour(juce::Colour(0xffff4028).withAlpha(.26f));
                g.fillEllipse(r.getX()+5,r.getCentreY()-lamp-3,2*lamp+6,2*lamp+6);}
        }
        if(actionSwitch&&active){
            // A tiny pale pilot identifies engaged processing without ever
            // painting the band red; red is reserved for true peak warnings.
            g.setColour(juce::Colour(0xffffeed8).withAlpha(.88f));
            g.fillEllipse(r.getRight()-10.f,r.getY()+6.f,3.5f,3.5f);
        }
        const auto warning=button.findColour(juce::TextButton::buttonColourId);
        if(!xray&&warning.getRed()>180&&warning.getGreen()<65&&warning.getBlue()<65){
            g.setColour(juce::Colour(0xffed1919).withAlpha(.28f+warning.getFloatAlpha()*.62f));
            g.fillRoundedRectangle(r.reduced(2.f),3.f);
        }
        if(over){g.setColour(juce::Colours::white.withAlpha(.08f));g.fillRoundedRectangle(r.reduced(2),3.f);}
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool,bool) override {
        if(omnis_)return;
        if(b.getButtonText()=="FREEZE"||b.getButtonText()=="RESUME"||b.getButtonText().startsWith("SONAR ")||b.getButtonText()=="HEAT MAP")return;
        if(b.getComponentID().startsWith("master-output-")){
            g.setColour(b.findColour(b.getToggleState()?juce::TextButton::textColourOnId:
                                                       juce::TextButton::textColourOffId));
            g.setFont(scalpel::finish::font(11.5f,b.getToggleState()));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(4),
                             juce::Justification::centred,1);
            return;
        }
        if(finish_){
            const auto label=b.getButtonText();
            const bool tab=label=="BAND MODE"||label=="CARVE"||label=="ANALYZE";
            if(tab||scalpel::finish::bandKeyIndex(label)>=0)return; // Legend is part of the registered atlas cell.
            const bool touch=label=="C1"||label=="C2"||label=="C3"||label=="C4"||
                label=="MONO"||label=="SOLO"||label.startsWith("PHASE")||label=="LIMIT"||
                label=="ON"||label=="OFF";
            const bool carveActive=(bool)b.getProperties().getWithDefault("carve-active",false);
            const bool lit=b.getToggleState()||b.isDown()||carveActive;
            g.setColour(!b.isEnabled()?scalpel::finish::secondary:
                touch?(lit?scalpel::finish::ice:scalpel::finish::secondary):scalpel::finish::text);
            g.setFont(scalpel::finish::font(18.f,false));
            auto bounds=label=="X-RAY"?b.getLocalBounds().withTrimmedLeft(15):b.getLocalBounds().reduced(5,2);
            if((label=="ON"||label=="OFF")&&(b.getToggleState()||b.isDown()||carveActive))
                bounds=bounds.translated(0,1);
            g.drawFittedText(label.startsWith("PHASE")?juce::String("PHASE"):label,bounds,juce::Justification::centred,1);
            return;
        }
        const bool xray=b.getButtonText()=="X-RAY";
        const bool reset=b.getButtonText()=="RESET";
        const auto tabText=b.getButtonText();
        const bool pageTab=tabText=="BAND MODE"||tabText=="CARVE"||tabText=="ANALYZE";
        if(pageTab){
            g.setColour(b.getToggleState()?juce::Colour(0xffedf7ff):juce::Colour(0xff9eb4c5));
            g.setFont(juce::Font(juce::FontOptions("Segoe UI",18.0f,juce::Font::bold)));
            g.drawFittedText(tabText,b.getLocalBounds().reduced(7,3),juce::Justification::centred,1);
            return;
        }
        const bool bandSelector=tabText.startsWith("BAND ");
        const bool carveSelector=tabText=="C1"||tabText=="C2"||tabText=="C3"||tabText=="C4";
        const bool deckSwitch=tabText=="ON"||tabText=="OFF";
        const bool lightHardware=b.getButtonText()=="OFF"||b.getButtonText()=="MONO"||
            b.getButtonText()=="SOLO"||b.getButtonText().startsWith("PHASE")||b.getButtonText()=="LIMIT";
        const bool depressedSwitch=b.getToggleState()&&
            (b.getButtonText()=="ON"||b.getButtonText()=="OFF"||
             b.getButtonText()=="MONO"||b.getButtonText()=="SOLO"||
             b.getButtonText().startsWith("PHASE")||b.getButtonText()=="LIMIT");
        g.setColour(b.isEnabled()?juce::Colour(xray?0xffff624b:
            reset?0xffe4f2ff:deckSwitch?(b.getToggleState()?0xfff2f6f8:0xffb8c8d2):
            (bandSelector||carveSelector||lightHardware)?0xff080d12:
            depressedSwitch?0xffedf7ff:0xffd9e7f2):juce::Colour(0xff788b99));
        g.setFont(juce::Font(juce::FontOptions("Segoe UI",bandSelector?17.0f:juce::jlimit(12.0f,17.0f,b.getHeight()*.43f),juce::Font::bold)));
        g.drawFittedText(b.getButtonText(),xray?b.getLocalBounds().withTrimmedLeft(15):b.getLocalBounds().reduced(5,2),
                         juce::Justification::centred,1);
    }
    void drawComboBox(juce::Graphics& g,int w,int h,bool,int,int,int,int,juce::ComboBox& box) override {
        auto r=juce::Rectangle<float>(1,1,(float)w-2,(float)h-2);
        if(omnis_){
            using namespace scalpel::omnis;
            auto body=juce::Rectangle<float>(0,0,(float)w,(float)h).withSizeKeepingCentre(controls::carouselWidth,controls::carouselHeight);
            g.setColour(juce::Colours::white.withAlpha(box.isEnabled()?.23f:.08f));g.drawRoundedRectangle(body.reduced(.5f),12,1);
            g.setColour(juce::Colours::white.withAlpha(box.isEnabled()?.50f:.15f));
            for(int side:{-1,1}){const float cx=w*.5f+side*(controls::carouselWidth*.5f-12);const float a=controls::carouselArrow*.5f;
                juce::Path p;p.startNewSubPath(cx-side*a*.55f,h*.5f-a);p.lineTo(cx,h*.5f);p.lineTo(cx-side*a*.55f,h*.5f+a);g.strokePath(p,juce::PathStrokeType(1));}return;
        }
        if(finish_){
            using A=scalpel::formidable::Art;
            const float chevronH=juce::jmin(22.f,r.getHeight()*.38f);
            const float chevronW=chevronH*2.f/3.f;
            const auto left=juce::Rectangle<float>{r.getX()+13.f,r.getCentreY()-chevronH*.5f,chevronW,chevronH};
            const auto right=juce::Rectangle<float>{r.getRight()-13.f-chevronW,r.getCentreY()-chevronH*.5f,chevronW,chevronH};
            juce::Graphics::ScopedSaveState saved(g);
            g.setOpacity(box.isMouseOver()?.86f:.58f);
            g.drawImage(scalpel::formidable::image(A::chevron_left_1086),left,juce::RectanglePlacement::centred);
            g.drawImage(scalpel::formidable::image(A::chevron_right_1086),right,juce::RectanglePlacement::centred);
            return;
        }
        g.setColour(juce::Colour(0xff02070b));g.fillRoundedRectangle(r.expanded(.8f),3.f);
        juce::ColourGradient inset(juce::Colour(0xff25292e),0,0,
                                  juce::Colour(0xff080a0d),0,(float)h,false);
        g.setGradientFill(inset);g.fillRoundedRectangle(r.reduced(1.f),2.f);
        g.setColour(juce::Colour(0xff858e96));g.drawRoundedRectangle(r,3.f,1.1f);
        g.setColour(juce::Colour(0xffe8f6ff));
        juce::Path arrow;arrow.startNewSubPath((float)w-20,h*.42f);arrow.lineTo((float)w-15,h*.6f);arrow.lineTo((float)w-10,h*.42f);
        g.strokePath(arrow,juce::PathStrokeType(1.6f));
    }
    void drawLabel(juce::Graphics& g,juce::Label& label) override {
        if(omnis_){
            if(label.isBeingEdited())return;
            const auto r=label.getLocalBounds().toFloat();
            if(dynamic_cast<juce::Slider*>(label.getParentComponent()))scalpel::omnis::number(g,label.getText(),r,label.isEnabled());
            else {const bool combo=dynamic_cast<juce::ComboBox*>(label.getParentComponent())!=nullptr;
                if(label.getProperties().contains("aura-baseline")){
                    scalpel::omnis::baselineText(g,label.getText(),r,(float)label.getProperties()["aura-baseline"],(float)label.getProperties().getWithDefault("aura-size",11.f),label.isEnabled()?.91f:.30f);return;
                }
                scalpel::omnis::text(g,label.getText(),r,combo?scalpel::omnis::controls::carouselFont:11.f,label.isEnabled()?(combo?.86f:.91f):.30f,false,combo?0.f:1.4f,
                    label.getJustificationType().testFlags(juce::Justification::left)?-1:0);}
            return;
        }
        if(finish_){
            if(label.getComponentID()=="master-caption"){
                juce::LookAndFeel_V4::drawLabel(g,label);
                return;
            }
            if(dynamic_cast<juce::Slider*>(label.getParentComponent())){
                const auto r=label.getLocalBounds().toFloat().reduced(.5f);
                if(!label.isBeingEdited()){
                    g.setOpacity(label.isEnabled()?1.f:.45f);
                    scalpel::finish::oledNumber(g,label.getText(),r.reduced(4,1));
                }
                return;
            }
            if(!label.isBeingEdited()){
                g.setColour(dynamic_cast<juce::ComboBox*>(label.getParentComponent())?scalpel::finish::text:label.isEnabled()?scalpel::finish::ink:scalpel::finish::ink.withAlpha(.55f));
                const auto r=label.getBorderSize().subtractedFrom(label.getLocalBounds());
                const bool combo=dynamic_cast<juce::ComboBox*>(label.getParentComponent())!=nullptr;
                const bool analyzeHeading=label.getText()=="HEAT MAP"||label.getText()=="VISUAL DECAY"||label.getText()=="FREEZE";
                auto f=scalpel::finish::font(analyzeHeading?20.f:label.getText().startsWith("BAND ")&&label.getText().contains("CARVE")?12.f:14.5f,true);
                if(!combo)f.setHorizontalScale(1.f);
                g.setFont(f);
                if(dynamic_cast<juce::ComboBox*>(label.getParentComponent()))
                    g.drawFittedText(label.getText(),r,label.getJustificationType(),1);
                else {
                    const float width=f.getStringWidthFloat(label.getText());
                    const float x=label.getJustificationType().testFlags(juce::Justification::horizontallyCentred)?r.getCentreX()-width*.5f:(float)r.getX();
                    juce::GlyphArrangement glyphs;glyphs.addLineOfText(f,label.getText(),x,r.getCentreY()+(f.getAscent()-f.getDescent())*.5f);glyphs.draw(g);
                }
            }
            return;
        }
        if(auto* slider=dynamic_cast<juce::Slider*>(label.getParentComponent())){
            const auto r=label.getLocalBounds().toFloat().reduced(.5f);
            g.setColour(slider->findColour(juce::Slider::textBoxBackgroundColourId));
            g.fillRoundedRectangle(r,3.f);
            g.setColour(slider->findColour(juce::Slider::textBoxOutlineColourId));
            g.drawRoundedRectangle(r,3.f,.8f);
            if(!label.isBeingEdited()){
                g.setColour(slider->findColour(juce::Slider::textBoxTextColourId));
                g.setFont(juce::Font(juce::FontOptions("Segoe UI",18.0f,juce::Font::bold)));
                g.drawFittedText(label.getText(),label.getLocalBounds().reduced(3,1),
                                 juce::Justification::centred,1);
            }
            return;
        }
        juce::LookAndFeel_V4::drawLabel(g,label);
    }
    void drawLinearSlider(juce::Graphics& g,int x,int y,int width,int height,float pos,float min,float max,
                          juce::Slider::SliderStyle style,juce::Slider& slider) override {
        if(style!=juce::Slider::LinearHorizontal){juce::LookAndFeel_V4::drawLinearSlider(g,x,y,width,height,pos,min,max,style,slider);return;}
        auto track=juce::Rectangle<float>((float)x,(float)y+height*.35f,(float)width,height*.3f);
        g.setColour(juce::Colour(0xff281e19));g.fillRoundedRectangle(track.expanded(2),3);
        g.setColour(juce::Colour(0xff4c3830));g.fillRoundedRectangle(track,2);
        auto fill=track.withWidth(juce::jlimit(0.f,(float)width,pos-x));
        juce::ColourGradient light(juce::Colour(0xffe4ba89),fill.getX(),fill.getY(),juce::Colour(0xff92644b),fill.getRight(),fill.getY(),false);
        g.setGradientFill(light);g.fillRoundedRectangle(fill,2);
        g.setColour(juce::Colour(0xffdec4a3));g.fillEllipse(pos-6,track.getCentreY()-6,12,12);
        g.setColour(juce::Colour(0xfffaf0dc));g.drawEllipse(pos-6,track.getCentreY()-6,12,12,.7f);
    }
};




