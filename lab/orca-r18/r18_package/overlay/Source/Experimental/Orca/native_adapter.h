#pragma once
#include "../ScalpelTrackBridge.h" // native Telemetry type, retained R14 definitions
#include "bridge.h"
#include <atomic>
namespace implant {
inline bool supportsTerritory(double lo,double hi) noexcept {return orca::NativeBridge::supportsTerritory(lo,hi);}
// Separate audition target: external -4 dBFS input bound is a precondition,
// NOT a live peak estimate or guaranteed ceiling for the full plugin.
// Default experimental target remains observe-only.
#if defined(SCALPEL_ORCA_AUDITION) && SCALPEL_ORCA_AUDITION
inline constexpr bool auditionEnabled=true;
#else
inline constexpr bool auditionEnabled=false;
#endif
class NativeTrack final : public prism::bands::v2::TrackDeltaSource {
    orca::NativeBridge bridge;
    std::atomic<bool> failed{false};
    static Telemetry native(orca::Telemetry t) noexcept {
        return {t.epoch,t.sample,t.sourceSample,t.fundamental,t.center,t.nominalCutDb,t.request,t.fresh};
    }
public:
    explicit NativeTrack(double sr,bool offline):bridge(sr,offline){}
    void configure(int b,double lo,double hi,int domain,bool enabled,bool present,bool muted,bool request) noexcept {
        bridge.setPolicy(b,{auditionEnabled,-4.0});
        bridge.configure(b,lo,hi,domain,enabled,present,muted,request&&!failed.load(std::memory_order_acquire));
    }
    void suspendAudio() noexcept {bridge.suspendAudio();}
    bool needsProcessing() const noexcept {return !failed.load(std::memory_order_acquire)&&bridge.needsProcessing();}
    void beginSample() noexcept override {if(!failed.load(std::memory_order_acquire))bridge.beginSample();}
    void beginBlock() noexcept {bridge.beginBlock();}
    size_t serviceWorker() noexcept {if(failed.load(std::memory_order_acquire))return 0;try{return bridge.serviceWorker();}catch(...){failed.store(true,std::memory_order_release);return 0;}}
    prism::bands::v2::TrackDelta delta(int b,const prism::bands::v2::Config& c,double m,double s,double am,double as) noexcept override {
        if(failed.load(std::memory_order_acquire))return {};
        auto d=bridge.delta(b,c,m,s,am,as);
        return auditionEnabled?d:prism::bands::v2::TrackDelta{};
    }
    void publish() noexcept {bridge.publish();}
    bool readTelemetry(int b,Telemetry& t) noexcept {orca::Telemetry z;if(!bridge.readTelemetry(b,z))return false;t=native(z);if(failed.load(std::memory_order_acquire))t={};return true;}
    Telemetry snapshotAudioOnly(int b) const noexcept {return failed.load(std::memory_order_acquire)?Telemetry{}:native(bridge.snapshotAudioOnly(b));}
};
}
