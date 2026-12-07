#pragma once
#include "ScalpelNativeTrack.h"
#include <atomic>
#include <chrono>
#include <thread>

namespace implant {
// Experimental lifecycle owner. Construct/destroy only when the host audio
// producer is quiescent. Offline/live mode is immutable for this lifetime.
// Neither beginBlock nor Engine::process starts, stops or waits for a thread.
class TrackWorkerOwner final {
    NativeTrack adapter_;
    std::atomic<bool> exit_{false};
    std::thread worker_;
public:
    explicit TrackWorkerOwner(double rate,bool offline):adapter_(rate,offline){
        if(!offline)worker_=std::thread([this]{
            while(!exit_.load(std::memory_order_acquire)){
                const auto serviced=adapter_.serviceWorker(); // bounded per-lane queue budget
                std::this_thread::sleep_for(std::chrono::milliseconds(serviced?1:3));
            }
        });
    }
    ~TrackWorkerOwner(){
        exit_.store(true,std::memory_order_release);
        if(worker_.joinable())worker_.join();
    }
    TrackWorkerOwner(const TrackWorkerOwner&)=delete;
    TrackWorkerOwner& operator=(const TrackWorkerOwner&)=delete;
    NativeTrack& audioOnly() noexcept {return adapter_;}
};
}
