#pragma once
#include <JuceHeader.h>
#include "../Source/ScalpelReferenceLayout.h"
#include <iostream>
#include <fstream>
#include <thread>
#include <atomic>
#include <mutex>
#if JUCE_WINDOWS && JUCE_PLUGINHOST_VST3
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// Hosted research gate: no access to the processor's diagnostic switch.
// Exercise the compiled VST3 through ordinary host parameter and audio APIs.
inline bool verifyPolyHostedAudio(const juce::String& modulePath){
    juce::AudioPluginFormatManager formats;formats.addFormat(new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> types;
    formats.getFormat(0)->findAllTypesForFile(types,modulePath);
    if(types.isEmpty()){
        const auto bundle=juce::File(modulePath).getParentDirectory().getParentDirectory().getParentDirectory();
        formats.getFormat(0)->findAllTypesForFile(types,bundle.getFullPathName());
    }
    if(types.isEmpty())return false;
    juce::String error;auto plugin=formats.createPluginInstance(*types[0],48000,512,error);
    if(!plugin){std::cerr<<error<<'\n';return false;}
    plugin->prepareToPlay(48000,512);
    const auto set=[&](const juce::String& name,float db){
        for(auto* p:plugin->getParameters())if(p->getName(128)==name){
            p->beginChangeGesture();p->setValueNotifyingHost(p->getValueForText(juce::String(db)));p->endChangeGesture();return true;
        }
        std::cerr<<"MATRIX hosted missing parameter "<<name<<'\n';return false;
    };
    juce::AudioBuffer<float> buffer(2,512);juce::MidiBuffer midi;
    auto measure=[&](double expectedMid,double expectedSide){
        double inM=0,inS=0,outM=0,outS=0;
        const auto start=juce::Time::getMillisecondCounterHiRes();
        for(int n=0;n<192;++n){
            for(int i=0;i<512;++i){
                const double phase=2.*juce::MathConstants<double>::pi*1000.*(n*512+i)/48000.;
                const double m=.005*std::sin(phase),s=.003*std::cos(phase);
                buffer.setSample(0,i,float(m+s));buffer.setSample(1,i,float(m-s));
                if(n>=96){inM+=m*m;inS+=s*s;}
            }
            plugin->processBlock(buffer,midi);
            if(n>=96)for(int i=0;i<512;++i){
                const double m=.5*(buffer.getSample(0,i)+buffer.getSample(1,i));
                const double s=.5*(buffer.getSample(0,i)-buffer.getSample(1,i));
                outM+=m*m;outS+=s*s;
            }
        }
        const double m=10.*std::log10(outM/inM),s=10.*std::log10(outS/inS);
        std::cout<<"MATRIX hosted measured MID="<<m<<" SIDE="<<s<<" elapsed_ms="<<juce::Time::getMillisecondCounterHiRes()-start<<'\n';
        return std::isfinite(m)&&std::isfinite(s)&&std::abs(m-expectedMid)<.08&&std::abs(s-expectedSide)<.08;
    };
    bool ok=measure(0.,0.)&&set("BAND 5 Poly Bank 2 Gain",6.)&&measure(0.,6.)&&
        set("BAND 5 Poly Bank 3 Gain",3.)&&measure(3.,9.)&&
        set("BAND 5 Poly Bank 1 Gain",-3.)&&measure(0.,9.)&&
        set("BAND 5 Gain",2.)&&measure(2.,11.);
    // Recall on an already prepared, ordinary hosted instance. Verify both
    // audible state and saved-bank independence after an intervening edit.
    juce::MemoryBlock saved;plugin->getStateInformation(saved);
    ok=ok&&saved.getSize()>0&&set("BAND 5 Poly Bank 2 Gain",-6.)&&measure(2.,-1.);
    if(ok){plugin->setStateInformation(saved.getData(),(int)saved.getSize());ok=measure(2.,11.);}
    plugin->releaseResources();
    if(ok){
        auto reopened=formats.createPluginInstance(*types[0],48000,512,error);
        if(!reopened)return false;
        plugin=std::move(reopened);
        plugin->setStateInformation(saved.getData(),(int)saved.getSize());
        plugin->prepareToPlay(48000,512);ok=measure(2.,11.);
        // Exercise actual hosted CARVE automation, including the SIDE bank,
        // rather than relying on BAND gain as a substitute.
        const auto setCarve=[&](const juce::String& prefix,float gain){
            return set(prefix+"Frequency",1000.)&&set(prefix+"Q",2.)&&
                set(prefix+"Gain",gain)&&set(prefix+"Enabled",1.);
        };
        ok=ok&&set("BAND 5 Gain",0.)&&set("BAND 5 Poly Bank 1 Gain",0.)&&
            set("BAND 5 Poly Bank 2 Gain",0.)&&set("BAND 5 Poly Bank 3 Gain",0.)&&measure(0.,0.);
        ok=ok&&setCarve("CARVE 5/1 Bank 3 ",6.)&&measure(0.,6.)&&
            setCarve("CARVE 5/1 Bank 2 ",-3.)&&measure(-3.,6.)&&
            setCarve("CARVE 5/1 MASTER ",3.)&&measure(0.,9.);
        // Legacy output-domain host automation must not isolate MATRIX.
        for(auto* param:plugin->getParameters())if(param->getName(128)=="Master Output Domain")
            param->setValueNotifyingHost(1.f);
        ok=ok&&measure(0.,9.);
        plugin->releaseResources();
    }
    return ok;
}

// Actual binary, two live plugin instances, independent native host peers.
// Focus handoffs and destruction are intentionally interleaved with boot.
inline bool verifyHostedEditorLifecycle(const juce::String& modulePath){
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    const auto fail=[](const char* msg){std::cerr<<"HOST EDITOR: "<<msg<<'\n';return false;};
    juce::AudioPluginFormatManager formats;formats.addFormat(new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> types;
    formats.getFormat(0)->findAllTypesForFile(types,modulePath);
    if(types.isEmpty()){
        const auto bundle=juce::File(modulePath).getParentDirectory().getParentDirectory().getParentDirectory();
        formats.getFormat(0)->findAllTypesForFile(types,bundle.getFullPathName());
    }
    if(types.isEmpty())return fail("scan");
    juce::String error;
    auto a=formats.createPluginInstance(*types[0],48000,512,error);
    auto b=formats.createPluginInstance(*types[0],48000,512,error);
    if(!a||!b)return fail("instantiate");
    a->prepareToPlay(48000,512);b->prepareToPlay(48000,512);
    auto open=[](juce::AudioPluginInstance& p,int x,int y){
        std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditorIfNeeded());
        if(e){e->setSize(1000,585);e->addToDesktop(0);e->setTopLeftPosition(x,y);e->setVisible(true);}
        return e;
    };
    auto other=open(*b,100,80);if(!other)return fail("second editor");
    juce::AudioProcessorParameter* power=nullptr;
    for(auto* param:a->getParameters())if(param->getName(128)=="Surgery Bypass")power=param;
    if(!power)return fail("host power parameter missing");
    // Audio runs on an independent thread while the GUI opens, hides and
    // destroys VST3 views. Never call processBlock on the message thread too.
    std::atomic<int> audioBlocks{0};std::atomic<bool> audioOkay{true};
    std::mutex slotMutex; // host owns the lifetime of the removable slot
    std::jthread audioWorker([&](std::stop_token stop){
        juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
        int64_t offset=0;
        while(!stop.stop_requested()){
            const auto processOne=[&](juce::AudioPluginInstance* plug){
                if(!plug)return;
                for(int i=0;i<512;++i){
                    const float x=.15f*std::sin(float(2.*juce::MathConstants<double>::pi*40.*(offset+i)/48000.));
                    audio.setSample(0,i,x);audio.setSample(1,i,x);
                }
                midi.clear();plug->processBlock(audio,midi);
                for(int c=0;c<2;++c)for(int i=0;i<512;++i)
                    if(!std::isfinite(audio.getSample(c,i)))audioOkay.store(false);
            };
            {const std::lock_guard<std::mutex> guard(slotMutex);processOne(a.get());}
            processOne(b.get()); // sibling audio continues while slot A is removed
            offset+=512;++audioBlocks;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    });
    for(int i=0;i<6;++i){
        auto e=open(*a,40,40);if(!e)return fail("first editor");
        e->toFront(true);pump(70);
        auto* peer=e->getPeer();if(!peer)return fail("first peer");
        auto hwnd=(HWND)peer->getNativeHandle();
        SetForegroundWindow(hwnd);pump(30);
        RECT rect{};GetClientRect(hwnd,&rect);POINT origin{};ClientToScreen(hwnd,&origin);
        const scalpel::omnis::Layout l(rect.right,rect.bottom);
        // Exact logical gain readout center, not the rotary surface.
        SetCursorPos(origin.x+(int)std::lround(l.ox+328.*l.scale),origin.y+(int)std::lround(l.oy+715.*l.scale));
        INPUT mouse[2]{};for(auto& input:mouse)input.type=INPUT_MOUSE;
        mouse[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;mouse[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        if(SendInput(2,mouse,sizeof(INPUT))!=2)return fail("numeric click");
        pump(50);
        pump(120); // live nonzero audio energy while editing
        if(i%2==0){
            other->toFront(true);other->grabKeyboardFocus();pump(30);
            other->setTopLeftPosition(100+i*8,80+i*5);pump(30);
            if(other->getScreenX()!=100+i*8||other->getScreenY()!=80+i*5)return fail("other peer movement");
            e->setVisible(false);pump(25);e->setVisible(true);pump(25);
        }
        e.reset();pump(75); // close without closing/committing the text editor first
        if(!other->isShowing()||!other->getPeer())return fail("other peer lost");
    }
    // Close the actual native HOST window via WM_CLOSE, rather than
    // directly deleting a standalone editor. The view is nested inside a
    // foreign HWND, and the host removes it during the close callback.
    struct CloseHost final : juce::DocumentWindow {
        bool closed=false;
        CloseHost():juce::DocumentWindow("SCALPEL hosted close",juce::Colours::black,juce::DocumentWindow::closeButton,true){}
        void closeButtonPressed() override {
            closed=true;setVisible(false);clearContentComponent();
        }
    };
    for(int n=0;n<8;++n){
        auto e=std::unique_ptr<juce::AudioProcessorEditor>(a->createEditorIfNeeded());
        if(!e)return fail("native close editor");
        e->setSize(1000,585);
        CloseHost host;
        host.setUsingNativeTitleBar(true);
        host.setContentNonOwned(e.get(),true);
        host.centreWithSize(1000,585);host.setVisible(true);host.toFront(true);
        pump(n%2==0?30:180);
        auto* peer=host.getPeer();if(!peer)return fail("native close host peer");
        // Native minimize/restore of a foreign top-level HWND, not a JUCE child hide.
        const auto hwnd=(HWND)peer->getNativeHandle();
        const auto oldPower=power->getValue();
        ShowWindow(hwnd,SW_MINIMIZE);pump(250);
        if(!IsIconic(hwnd)||power->getValue()!=oldPower)return fail("native minimize changed power");
        ShowWindow(hwnd,SW_RESTORE);pump(250);
        if(IsIconic(hwnd)||power->getValue()!=oldPower||!other->isShowing())return fail("native restore");
        if(!PostMessageW(hwnd,WM_CLOSE,0,0))return fail("post WM_CLOSE");
        pump(60);
        if(!host.closed||e->isShowing())return fail("native close did not detach");
        e.reset();pump(60);
        if(!other->isShowing()||!other->getPeer())return fail("neighbor lost after native WM_CLOSE");
    }
    // Explicit close phases: an active shader/CRT shutdown must never be
    // waited on or restarted by host editor hide or peer destruction.
    for(int phase=0;phase<3;++phase){
        power->setValueNotifyingHost(phase==1?1.f:0.f);
        auto e=open(*a,40,40);if(!e)return fail("phase editor");
        pump(phase==0?2100:80);
        if(phase==0)power->setValueNotifyingHost(1.f); // begin collapse
        if(phase==1)power->setValueNotifyingHost(0.f); // begin ignition
        pump(50);
        const float savedPower=power->getValue();
        e->setVisible(false);e->removeFromDesktop();e.reset();
        pump(80);
        if(power->getValue()!=savedPower)return fail("close changed audio bypass");
        pump(80);
        if(!other->isShowing()||!other->getPeer())return fail("neighbor lost during CRT close");
    }
    // Simulate removing a mixer slot, not merely closing its UI. The host
    // stops routing to A but leaves B actively processing and visible.
    // No message pump between queued parameter/state work and destruction.
    for(int cycle=0;cycle<6;++cycle){
        std::unique_ptr<juce::AudioProcessorEditor> removingEditor;
        if(cycle%2==0){
            removingEditor=open(*a,40,40);
            if(!removingEditor)return fail("remove slot editor");
            pump(35);
        }
        const int before=audioBlocks.load();
        std::unique_ptr<juce::AudioPluginInstance> removed;
        {
            const std::lock_guard<std::mutex> guard(slotMutex);
            removed=std::move(a);
        }
        juce::MemoryBlock state;removed->getStateInformation(state);
        if(state.getSize()==0)return fail("remove slot state");
        removed->setStateInformation(state.getData(),(int)state.getSize());
        removingEditor.reset();
        const double unloadStart=juce::Time::getMillisecondCounterHiRes();
        removed->releaseResources();
        removed->releaseResources(); // setActive(false), then terminate
        removed.reset();
        const double unloadMs=juce::Time::getMillisecondCounterHiRes()-unloadStart;
        std::cout<<"MIXER SLOT unload cycle "<<cycle<<" duration_ms="<<unloadMs<<'\n';
        if(unloadMs>5000.)return fail("mixer slot teardown exceeded 5 seconds");
        pump(100);
        if(audioBlocks.load()<=before||!other->isShowing()||!other->getPeer())
            return fail("other mixer slot interrupted");
        if(cycle<5){
            auto replacement=formats.createPluginInstance(*types[0],48000,512,error);
            if(!replacement)return fail("reinsert slot");
            replacement->prepareToPlay(48000,512);
            const std::lock_guard<std::mutex> guard(slotMutex);a=std::move(replacement);
        }
    }
    other.reset();pump(60);
    audioWorker.request_stop();audioWorker.join();
    if(!audioOkay.load()||audioBlocks.load()<20)return fail("concurrent audio failed");
    b->releaseResources();b.reset();pump(100);
    // Direct processor coverage for an overlapping release/process callback
    // without relying on the host wrapper to serialize its lifecycle.
    auto direct=std::make_unique<PRISMVSTAudioProcessor>();
    direct->prepareToPlay(48000,512);
    std::atomic<bool> directOkay{true};std::atomic<int> directBlocks{0};
    std::jthread directAudio([&](std::stop_token stop){
        juce::AudioBuffer<float> block(2,512);juce::MidiBuffer midi;
        while(!stop.stop_requested()){
            for(int c=0;c<2;++c)for(int i=0;i<512;++i)block.setSample(c,i,.05f);
            direct->processBlock(block,midi);
            for(int c=0;c<2;++c)for(int i=0;i<512;++i)
                if(!std::isfinite(block.getSample(c,i)))directOkay.store(false);
            ++directBlocks;std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    for(int cycle=0;cycle<4;++cycle){
        pump(25);direct->releaseResources();direct->releaseResources();pump(25);
        if(cycle<3)direct->prepareToPlay(48000,512);
    }
    directAudio.request_stop();directAudio.join();
    juce::AudioBuffer<float> afterRelease(2,512);juce::MidiBuffer midi;
    for(int c=0;c<2;++c)for(int i=0;i<512;++i)afterRelease.setSample(c,i,.123f);
    direct->processBlock(afterRelease,midi);
    if(!directOkay.load()||directBlocks.load()<4)return fail("overlapping release audio");
    for(int c=0;c<2;++c)for(int i=0;i<512;++i)
        if(afterRelease.getSample(c,i)!=.123f)return fail("released processor did not pass through");
    direct.reset();pump(100);
    std::cout<<"PASS VST3 mixer slot removal/reinsert, sibling playback, pending recall, repeated release and overlapping processor callbacks\n";
    return true;
}

// Unlike editor-destruction tests, this gate checks the Windows loader's
// actual module mapping after the LAST hosted instance and format are gone.
// GetModuleHandleW does not acquire a module reference. Never force a release
// or pin a module: host normal ownership and WM message pumping must suffice.
inline bool verifyHostedModuleUnload(const juce::String& modulePath){
    const auto file=juce::File(modulePath);
    const auto loaded=[&](){return GetModuleHandleW(file.getFullPathName().toWideCharPointer())!=nullptr
        || GetModuleHandleW(file.getFileName().toWideCharPointer())!=nullptr;};
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    const auto fail=[](const char* msg){std::cerr<<"MODULE UNLOAD: "<<msg<<std::endl;return false;};
    if(!file.existsAsFile()||loaded())return fail("entry: module missing or already mapped");
    for(int cycle=0;cycle<3;++cycle){
        std::cout<<"MODULE UNLOAD cycle "<<cycle+1<<" scan"<<std::endl;
        {
            juce::AudioPluginFormatManager formats;formats.addFormat(new juce::VST3PluginFormat());
            juce::OwnedArray<juce::PluginDescription> types;
            formats.getFormat(0)->findAllTypesForFile(types,modulePath);
            if(types.isEmpty()){
                auto bundle=file.getParentDirectory().getParentDirectory().getParentDirectory();
                formats.getFormat(0)->findAllTypesForFile(types,bundle.getFullPathName());
            }
            if(types.isEmpty())return fail("scan");
            juce::String error;
            auto plugin=formats.createPluginInstance(*types[0],48000,512,error);
            if(!plugin||!loaded())return fail("instance did not map module");
            plugin->prepareToPlay(48000,512);
            // Exercise both ordinary and X-RAY graphics; X-RAY remains a
            // separately owned GPU compute device where hardware supports it.
            juce::AudioProcessorParameter* xray=nullptr;
            for(auto* p:plugin->getParameters())if(p->getName(128)=="X-RAY Visualizer")xray=p;
            if(!xray)return fail("X-RAY parameter missing");
            xray->setValueNotifyingHost(cycle==0?0.f:1.f);
            for(int reopen=0;reopen<2;++reopen){
                std::unique_ptr<juce::AudioProcessorEditor> editor(plugin->createEditorIfNeeded());
                if(!editor)return fail("editor");
                editor->setSize(1000,585);editor->addToDesktop(0);editor->setVisible(true);
                if(!editor->getPeer())return fail("native peer");
                juce::AudioBuffer<float> audio(2,512);juce::MidiBuffer midi;
                for(int block=0;block<24;++block){
                    for(int i=0;i<512;++i){
                        auto v=.1f*std::sin(float(2.*juce::MathConstants<double>::pi*55.*(block*512+i)/48000.));
                        audio.setSample(0,i,v);audio.setSample(1,i,v);
                    }
                    plugin->processBlock(audio,midi);if(block%4==0)pump(20);
                }
                pump(120);
                if(reopen==0){auto hwnd=(HWND)editor->getPeer()->getNativeHandle();ShowWindow(hwnd,SW_MINIMIZE);pump(60);ShowWindow(hwnd,SW_RESTORE);pump(60);}
                editor.reset();pump(100);
                if(!loaded())return fail("module unmapped with processor alive");
            }
            std::cout<<"MODULE UNLOAD releasing last instance"<<std::endl;
            plugin->releaseResources();plugin.reset();
        }
        // Windows may defer a native window-class/module release to the
        // next message dispatch. Assert actual unload, not just destructors.
        for(int i=0;i<50&&loaded();++i)pump(100);
        if(loaded())return fail("module still mapped after normal host release");
        std::cout<<"MODULE UNLOAD cycle "<<cycle+1<<" PASS: module unmapped"<<std::endl;
    }
    return true;
}

// Loads the built VST3 in a real JUCE host. Captures native window pixels,
// including its embedded HWND; Component snapshots alone miss hosted HWNDs.
inline bool captureScalpelModule(const juce::String& modulePath,bool polyCapture=false){
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    juce::AudioPluginFormatManager formats;formats.addFormat(new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> types;
    formats.getFormat(0)->findAllTypesForFile(types,modulePath);
    if(types.isEmpty()){
        const auto bundle=juce::File(modulePath).getParentDirectory().getParentDirectory().getParentDirectory();
        formats.getFormat(0)->findAllTypesForFile(types,bundle.getFullPathName());
    }
    if(types.isEmpty()){std::cerr<<"MODULE CAPTURE: VST3 scan failed\n";return false;}
    juce::String error;auto plugin=formats.createPluginInstance(*types[0],48000,512,error);
    if(!plugin){std::cerr<<"MODULE CAPTURE: "<<error<<'\n';return false;}
    plugin->prepareToPlay(48000,512);
    const auto parameter=[&](const juce::String& name)->juce::AudioProcessorParameter*{
        for(auto* p:plugin->getParameters())if(p->getName(128)==name)return p;
        return nullptr;
    };
    const auto setText=[&](const juce::String& name,const juce::String& value){
        auto* p=parameter(name);if(!p){std::cerr<<"MODULE CAPTURE: missing "<<name<<'\n';return false;}
        p->beginChangeGesture();p->setValueNotifyingHost(p->getValueForText(value));p->endChangeGesture();return true;
    };
    if(!setText("CARVE 3/4 Frequency","215.87")||!setText("CARVE 3/4 Cut Depth","0.00")||!setText("CARVE 3/4 Q","0.300"))return false;
    auto* enabled=parameter("CARVE 3/4 Enabled");auto* xray=parameter("X-RAY Visualizer");
    if(!enabled||!xray)return false;
    enabled->setValueNotifyingHost(1.f);xray->setValueNotifyingHost(1.f);
    if(std::abs(parameter("CARVE 3/4 Frequency")->getCurrentValueAsText().getFloatValue()-215.87f)>.02f||
       std::abs(parameter("CARVE 3/4 Q")->getCurrentValueAsText().getFloatValue()-.3f)>.001f)return false;
    // CI-owned virtual display only. A full-size native capture must not be
    // truncated by an undersized server desktop. Restore its mode on exit.
    struct DisplayMode {
        DEVMODEW original{};bool changed=false;
        DisplayMode(){
            original.dmSize=sizeof(original);
            if(!EnumDisplaySettingsW(nullptr,ENUM_CURRENT_SETTINGS,&original))return;
            if(original.dmPelsWidth>=1424&&original.dmPelsHeight>=836)return;
            DEVMODEW next=original;next.dmPelsWidth=1920;next.dmPelsHeight=1080;
            next.dmFields=DM_PELSWIDTH|DM_PELSHEIGHT;
            changed=ChangeDisplaySettingsW(&next,0)==DISP_CHANGE_SUCCESSFUL;
            if(!changed){
                for(DWORD i=0;i<256;++i){
                    DEVMODEW candidate{};candidate.dmSize=sizeof(candidate);
                    if(!EnumDisplaySettingsW(nullptr,i,&candidate))break;
                    if(candidate.dmPelsWidth<1424||candidate.dmPelsHeight<836)continue;
                    if(ChangeDisplaySettingsW(&candidate,0)==DISP_CHANGE_SUCCESSFUL){changed=true;break;}
                }
            }
        }
        ~DisplayMode(){if(changed)ChangeDisplaySettingsW(&original,0);}
    } display;
    std::unique_ptr<juce::AudioProcessorEditor> editor(plugin->createEditorIfNeeded());
    if(!editor){std::cerr<<"MODULE CAPTURE: VST3 has no editor\n";return false;}
    editor->setSize(1344,786);editor->addToDesktop(0);editor->setTopLeftPosition(30,30);editor->setVisible(true);pump(300);
    auto* peer=editor->getPeer();if(!peer)return false;
    const auto window=(HWND)peer->getNativeHandle();SetForegroundWindow(window);pump(120);
    const auto click=[&](double x,double y){
        RECT rect{};GetClientRect(window,&rect);POINT origin{0,0};ClientToScreen(window,&origin);
        const scalpel::omnis::Layout layout(rect.right-rect.left,rect.bottom-rect.top);
        SetCursorPos(origin.x+(int)std::lround(layout.ox+x*layout.scale),origin.y+(int)std::lround(layout.oy+y*layout.scale));
        INPUT input[2]{};for(auto& i:input)i.type=INPUT_MOUSE;
        input[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;input[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        if(SendInput(2,input,sizeof(INPUT))!=2)return false;
        pump(100);return true;
    };
    const auto capture=[&](const juce::String& name,
                           juce::Point<int> cursor=juce::Point<int>{110,45}){
        RECT r{};GetClientRect(window,&r);POINT origin{0,0};ClientToScreen(window,&origin);
        const int width=r.right-r.left,height=r.bottom-r.top;
        if(width!=1344||height!=786){std::cerr<<"MODULE CAPTURE: native client size "<<width<<'x'<<height<<'\n';return false;}
        SetCursorPos(origin.x+cursor.x,origin.y+cursor.y);pump(65);
        HDC screen=GetDC(nullptr),memory=CreateCompatibleDC(screen);void* bytes=nullptr;
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        HBITMAP bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bytes,nullptr,0);
        if(!bitmap||!memory||!bytes){if(bitmap)DeleteObject(bitmap);if(memory)DeleteDC(memory);ReleaseDC(nullptr,screen);return false;}
        const auto old=SelectObject(memory,bitmap);
        const bool copied=BitBlt(memory,0,0,width,height,screen,origin.x,origin.y,SRCCOPY|CAPTUREBLT)!=0;
        GdiFlush();
        auto image=juce::SoftwareImageType{}.convert(juce::Image(juce::Image::RGB,width,height,true));
        if(copied){
            juce::Image::BitmapData pixels(image,juce::Image::BitmapData::writeOnly);
            const auto* bgra=static_cast<const unsigned char*>(bytes);
            for(int y=0;y<height;++y)for(int x=0;x<width;++x){
                const auto* c=bgra+4*(y*width+x);pixels.setPixelColour(x,y,juce::Colour(c[2],c[1],c[0]));
            }
        }
        SelectObject(memory,old);DeleteObject(bitmap);DeleteDC(memory);ReleaseDC(nullptr,screen);
        if(!copied)return false;
        // A native child that did not paint produces a blank capture.
        int lit=0;for(int y=0;y<height;y+=4)for(int x=0;x<width;x+=4)
            if(image.getPixelAt(x,y).getPerceivedBrightness()>.18f)++lit;
        // The 1.0.8.6 keys are black glass rather than the retired ivory
        // material. Require substantial visible edge/text detail inside BAND7
        // so a blank or clipped hosted HWND still fails deterministically.
        int bandDetail=0;
        const scalpel::omnis::Layout layout(1344,786);const float c01Scale=layout.scale*1280.f/1120.f;
        const auto key=scalpel::reference::band(6).toFloat().transformedBy(juce::AffineTransform::scale(c01Scale).translated(layout.ox,layout.oy+111*layout.scale-100.5f*c01Scale)).toNearestInt().reduced(6);
        for(int y=key.getY();y<key.getBottom();++y)for(int x=key.getX();x<key.getRight();++x){
            const auto c=image.getPixelAt(x,y);
            if(c.getPerceivedBrightness()>.12f)++bandDetail;
        }
        if(lit<1500||bandDetail<400){
            juce::FileOutputStream failure(juce::File::getCurrentWorkingDirectory().getChildFile("surgery-ui-VST3-capture-failure.png"));
            juce::PNGImageFormat().writeImageToStream(image,failure);
            std::cerr<<"MODULE CAPTURE: blank/clipped native window; lit="<<lit<<" BAND7 detail="<<bandDetail<<'\n';return false;
        }
        juce::FileOutputStream out(juce::File::getCurrentWorkingDirectory().getChildFile(name));out.setPosition(0);out.truncate();
        return juce::PNGImageFormat().writeImageToStream(image,out);
    };
    const auto hitBand=[&](int i){const auto c=scalpel::reference::band(i).getCentre().toFloat();return click(c.x*1280.f/1120.f,(c.y-100.5f)*1280.f/1120.f+111.f);};
    const auto hit=[&](juce::Rectangle<int> box){return click(box.getCentreX(),box.getCentreY());};
    using namespace scalpel::reference;
    bool ok=hitBand(2)&&hit(tab(1))&&hit(carveSlot(3))&&capture("surgery-ui-VST3-CARVE-1344x786.png");
    ok=ok&&hit(switchBounds(false))&&capture("surgery-ui-VST3-CARVE-ON.png");
    ok=ok&&hit(switchBounds(true))&&capture("surgery-ui-VST3-CARVE-OFF.png");
    ok=ok&&hit(tab(0))&&capture("surgery-ui-VST3-BAND-1344x786.png");
    ok=ok&&hit(switchBounds(false))&&capture("surgery-ui-VST3-BAND-ON.png");
    ok=ok&&hit(switchBounds(true))&&capture("surgery-ui-VST3-BAND-OFF.png");
    // Reference BAND fixture: native client pixels, BAND1/ON, digital silence.
    ok=ok&&hitBand(0)&&hit(switchBounds(false))&&capture("surgery-ui-VST3-IVORY-REFERENCE-BAND.png");
    // An additional known input proves that FFT and meters remain audio-driven.
    juce::Random noise(1071645);juce::AudioBuffer<float> block(2,512);juce::MidiBuffer midi;
    float bass=0;
    for(int n=0;n<80;++n){
        for(int i=0;i<512;++i){bass+=.025f*((noise.nextFloat()*2-1)-bass);
            const float sample=.65f*bass+.035f*std::sin((n*512+i)*juce::MathConstants<float>::twoPi*110.f/48000.f);
            block.setSample(0,i,sample);block.setSample(1,i,sample*.85f);}
        plugin->processBlock(block,midi);if(n%4==3)pump(12);
    }
    ok=ok&&capture("surgery-ui-VST3-IVORY-BAND-AUDIO.png");
    ok=ok&&hit(bandAction(0))&&hit(bandAction(1))&&hit(bandAction(2))&&hit(bandAction(3));
    const auto lens=plot().transformedBy(juce::AffineTransform::scale(1.2f));
    const juce::Point<int> hover{juce::roundToInt(lens.getRight()-34.f),
        juce::roundToInt(lens.getCentreY()+6.f)};
    ok=ok&&capture("surgery-ui-VST3-HOVER-ACTIONS.png",hover);
    ok=ok&&hit(bandAction(0))&&hit(bandAction(1))&&hit(bandAction(2))&&hit(bandAction(3));
    ok=ok&&setText("BAND 1 Gain","24")&&setText("BAND 1 Dynamics Mode","176E")
        &&setText("BAND 1 Comp Calibration","-9");
    pump(65);
    ok=ok&&capture("scalpel-VST3-10842-UNIFIED-GRAPH.png",hover);
    ok=ok&&setText("BAND 1 Gain","0")&&setText("BAND 1 Dynamics Mode","Off")
        &&setText("BAND 1 Comp Calibration","0");
    ok=ok&&hit(tab(3))&&capture("surgery-ui-VST3-ANALYZE-1344x786.png");
    // WP09D native optical evidence: same built module and real Windows HWND,
    // independent of the later composite recovery test. Capture all modes
    // on a stationary calibrated multitone signal, including a sub-bass peak.
    // Keep the fixture low enough to avoid actual clipping.
    auto* optical=parameter("BLACK BLOOD Optical Mode");
    auto* liquid=parameter("BLACK BLOOD Material");
    auto* heat=parameter("Measured Spectral Energy Fill");
    if(!optical||!liquid||!heat)return false;
    const float previousOptical=optical->getValue(),previousLiquid=liquid->getValue(),
        previousHeat=heat->getValue(),previousXray=xray->getValue();
    auto setVisual=[](juce::AudioProcessorParameter* p,float v){
        p->beginChangeGesture();p->setValueNotifyingHost(v);p->endChangeGesture();
    };
    long long opticalSample=0;
    const auto feedOptical=[&](int blocks){
        constexpr double pi=3.14159265358979323846;
        for(int n=0;n<blocks;++n){
            for(int i=0;i<512;++i,++opticalSample){
                const double t=opticalSample/48000.;
                const float s=(float)(.32*std::sin(2*pi*55*t)+.11*std::sin(2*pi*110*t)
                    +.065*std::sin(2*pi*220*t)+.048*std::sin(2*pi*440*t)
                    +.037*std::sin(2*pi*880*t)+.027*std::sin(2*pi*1760*t)
                    +.020*std::sin(2*pi*3520*t)+.012*std::sin(2*pi*7040*t));
                block.setSample(0,i,s);block.setSample(1,i,s);
            }
            plugin->processBlock(block,midi);if(n%4==3)pump(12);
        }
        pump(80);
    };
    struct OpticalCase {const char* name;int mode;bool liquid,heat,xray;};
    const OpticalCase opticalCases[]{
        {"PHANTOM",0,false,false,false},{"FUSION",1,false,false,false},
        {"HEATMAP",0,false,true,false},{"MATRIX",3,false,false,false},
        {"LIQUID",0,true,false,false},{"XRAY",0,false,false,true},
        {"XRAY-LIQUID",0,true,false,true},{"XRAY-HEAT",0,false,true,true},
        {"XRAY-MATRIX",3,false,false,true},{"XRAY-FUSION",1,false,false,true}
    };
    std::ofstream opticalEvidence("surgery-vst3-optical-capture.csv");
    opticalEvidence<<"specimen,mode,liquid,heat,xray,fft_fixture,snapshot_ok\n";
    for(const auto& specimen:opticalCases){
        setVisual(optical,specimen.mode/3.f);setVisual(liquid,specimen.liquid?1.f:0.f);
        setVisual(heat,specimen.heat?1.f:0.f);setVisual(xray,specimen.xray?1.f:0.f);
        feedOptical(48);
        const bool captured=capture("surgery-ui-VST3-OPTICS-"+juce::String(specimen.name)+".png");
        opticalEvidence<<specimen.name<<','<<specimen.mode<<','<<specimen.liquid<<','<<specimen.heat<<','<<specimen.xray<<",55-7040Hz,"<<captured<<'\n';
        ok=ok&&captured;
    }
    // The stationary multitone fixture intentionally leaves gaps between
    // harmonics. Use the existing recorded singing fixture for a continuous
    // spectral anatomy comparison, not an invented fill under empty FFT bins.
    juce::AudioFormatManager opticalFormats;opticalFormats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> opticalReader(opticalFormats.createReaderFor(
        juce::File::getCurrentWorkingDirectory().getChildFile("surgery-test-music.ogg")));
    if(!opticalReader||opticalReader->lengthInSamples<512){std::cerr<<"MODULE CAPTURE: recorded optical fixture missing\n";return false;}
    juce::AudioBuffer<float> opticalMusic(2,(int)opticalReader->lengthInSamples);
    if(!opticalReader->read(&opticalMusic,0,opticalMusic.getNumSamples(),0,true,true))return false;
    const auto feedMusic=[&](){
        for(int n=0;n<96;++n){
            for(int i=0;i<512;++i){
                const double position=(n*512+i)*opticalReader->sampleRate/48000.;
                const int a=(int)std::fmod(position,opticalMusic.getNumSamples());
                const int b=(a+1)%opticalMusic.getNumSamples();const float f=(float)(position-std::floor(position));
                for(int ch=0;ch<2;++ch)block.setSample(ch,i,.7f*std::lerp(opticalMusic.getSample(ch,a),opticalMusic.getSample(ch,b),f));
            }
            plugin->processBlock(block,midi);if(n%4==3)pump(12);
        }
        pump(80);
    };
    // Same source segment per case, but temporal material histories and GUI
    // scheduling may differ; this is evidence for inspection, not equality.
    for(const auto& specimen:opticalCases){
        // Capture both swapped companion identities against the same real
        // vocal fixture, in addition to the existing five music cases.
        if(juce::String(specimen.name)!="FUSION"&&juce::String(specimen.name)!="HEATMAP"&&
           juce::String(specimen.name)!="MATRIX"&&juce::String(specimen.name)!="XRAY"&&
           juce::String(specimen.name)!="XRAY-LIQUID"&&juce::String(specimen.name)!="PHANTOM"&&
           juce::String(specimen.name)!="LIQUID")continue;
        setVisual(optical,specimen.mode/3.f);setVisual(liquid,specimen.liquid?1.f:0.f);
        setVisual(heat,specimen.heat?1.f:0.f);setVisual(xray,specimen.xray?1.f:0.f);
        feedMusic();
        const bool captured=capture("surgery-ui-VST3-MUSIC-"+juce::String(specimen.name)+".png");
        opticalEvidence<<"MUSIC-"<<specimen.name<<','<<specimen.mode<<','<<specimen.liquid<<','<<specimen.heat<<','<<specimen.xray<<",recorded-singing,"<<captured<<'\n';
        ok=ok&&captured;
    }
    // Isolate bass impact and relaxation with a repeated, bounded 55 Hz
    // signal. Snapshot checkpoints are input sample counts, not promises of
    // exact wall-clock animation time (capture and message pumping take time).
    setVisual(optical,0.f);setVisual(heat,0.f);setVisual(xray,1.f);
    for(int enabled:{0,1}){
        setVisual(liquid,(float)enabled);
        // Establish the same quiet input before each excitation.
        for(int n=0;n<96;++n){block.clear();plugin->processBlock(block,midi);if(n%4==3)pump(12);}
        pump(100);
        int frame=0;
        for(int n=0;n<36;++n){
            for(int i=0;i<512;++i,++frame){
                const double ts=frame/48000.;
                const float env=(float)(std::min(1.,ts/.008)*std::exp(-ts/.12));
                const float s=(float)(.65*env*std::sin(juce::MathConstants<double>::twoPi*55.*ts));
                block.setSample(0,i,s);block.setSample(1,i,s);
            }
            plugin->processBlock(block,midi);pump(12);
            if(n==3||n==11||n==35){
                const auto name="IMPACT-LIQUID-"+juce::String(enabled)+"-"+juce::String(frame);
                const bool captured=capture("surgery-ui-VST3-"+name+".png");
                opticalEvidence<<name<<",0,"<<enabled<<",0,1,55Hz-decaying-burst,"<<captured<<'\n';
                ok=ok&&captured;
            }
        }
    }
    // Restore the host fixture for the pre-existing calibration captures.
    setVisual(optical,previousOptical);setVisual(liquid,previousLiquid);
    setVisual(heat,previousHeat);setVisual(xray,previousXray);pump(80);

    // Actual compiled pointer/readout calibration. These are live host values,
    // not artwork or replacement waveforms. Restore the capture fixture below.
    ok=ok&&hitBand(2)&&hit(tab(0));
    for(int p=0;p<=2;++p){
        ok=ok&&setText("BAND 3 Compression Threshold",juce::String(-30*p));pump(80);
        ok=ok&&capture("surgery-ui-VST3-CALIBRATION-THRESHOLD-"+juce::String(p*50)+".png");
    }
    ok=ok&&setText("BAND 3 Compression Threshold","0")&&hit(tab(1))&&hit(carveSlot(3));
    for(int p=0;p<=2;++p){
        const double q=.3*std::pow(96./.3,p*.5);
        ok=ok&&setText("CARVE 3/4 Q",juce::String(q,6));pump(80);
        ok=ok&&capture("surgery-ui-VST3-CALIBRATION-TIGHTNESS-"+juce::String(p*50)+".png");
    }
    ok=ok&&setText("CARVE 3/4 Q","0.300");
    // Native evidence for the new combined contours; keep the existing
    // calibration and optical captures intact. Verify bank navigation is
    // through the existing hosted-window capture harness.
    if(polyCapture){
    ok=ok&&setText("BAND 5 Poly Bank 2 Gain","6")&&setText("BAND 5 Poly Bank 3 Gain","3")
        &&setText("BAND 5 Poly Bank 1 Gain","-3")&&setText("BAND 5 Gain","2");
    ok=ok&&hitBand(4)&&hit(masterCaption())&&hit(tab(1))&&capture("polyprecision-MASTER-CARVE.png");
    ok=ok&&hit(tab(3))&&capture("polyprecision-MASTER-ANALYZE.png");
    ok=ok&&hit(tab(0))&&capture("polyprecision-MASTER-BAND.png");
    for(int d=0;d<3;++d){
        ok=ok&&hit(masterButton(d))&&hit(tab(1))&&capture("polyprecision-DOMAIN-"+juce::String(d)+".png");
    }
    ok=ok&&hit(masterCaption());
    }
    std::ofstream evidence("surgery-vst3-capture.csv");
    evidence<<"version,"<<types[0]->version<<"\n";
    evidence<<"module,"<<modulePath<<"\neditor,1344x786\nfrequency,"<<parameter("CARVE 3/4 Frequency")->getCurrentValueAsText()<<"\nq,"<<parameter("CARVE 3/4 Q")->getCurrentValueAsText()<<"\n";
    editor->setVisible(false);editor->removeFromDesktop();editor.reset();plugin->releaseResources();
    if(ok)std::cout<<"MODULE CAPTURE: built VST3 loaded in JUCE host; native CARVE/BAND/ANALYZE captured at 1344x786; fixture preserved\n";
    return ok;
}
#endif




