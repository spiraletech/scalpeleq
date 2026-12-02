#pragma once

#include <atomic>
#include <cstdint>

namespace scalpel::analysis {

// Worker-only absolute-position window tracker. No allocation or locks.
template<int Window, int Hop>
class AnalyzerContinuity {
    static_assert(Window>0 && Hop>0);
public:
    struct Event { bool gap=false, ready=false; };
    void reset() noexcept { *this={}; }
    Event accept(std::uint64_t position) noexcept {
        Event e;
        e.gap=position!=next_;
        if(e.gap){count_=0;hop_=0;}
        next_=position+1;
        if(count_<Window){
            ++count_;
            e.ready=count_==Window;
        }else if(++hop_>=Hop){
            hop_=0;e.ready=true;
        }
        return e;
    }
    [[nodiscard]] std::uint64_t first() const noexcept {
        return next_-static_cast<std::uint64_t>(count_);
    }
    [[nodiscard]] bool current(std::uint64_t lossEnd) const noexcept {
        return count_==Window && first()>=lossEnd;
    }
private:
    std::uint64_t next_=0;
    int count_=0,hop_=0;
};

// Routing context is captured on the audio producer, never inferred by
// the delayed FFT worker. "Settled" describes routing authority, not every
// internal filter or dynamics envelope.
enum class RoutingValidity : unsigned { unknown, mixed, settled };
struct RoutingContext {
    std::uint64_t token=0;
    static RoutingContext make(int projection,int master,unsigned solo,
                               bool known,bool transition,std::uint64_t revision) noexcept {
        return { (revision<<16) | (static_cast<std::uint64_t>(projection)&3u)
            | ((static_cast<std::uint64_t>(master)&3u)<<2)
            | ((static_cast<std::uint64_t>(solo)&127u)<<4)
            | (known?1ull<<11:0) | (transition?1ull<<12:0) };
    }
    int projection() const noexcept {return static_cast<int>(token&3u);}
    int master() const noexcept {return static_cast<int>((token>>2)&3u);}
    unsigned soloMask() const noexcept {return static_cast<unsigned>((token>>4)&127u);}
    bool known() const noexcept {return (token&(1ull<<11))!=0;}
    bool transitioning() const noexcept {return (token&(1ull<<12))!=0;}
    std::uint64_t revision() const noexcept {return token>>16;}
};
template<int Window> class RoutingWindow {
    static_assert(Window>0);
public:
    void reset() noexcept {*this={};}
    void accept(RoutingContext value,bool gap) noexcept {
        if(gap||run_==0||value.token!=last_.token)run_=1;
        else if(run_<Window)++run_;
        last_=value;
    }
    RoutingContext latest() const noexcept {return last_;}
    RoutingValidity validity() const noexcept {
        if(run_==0)return RoutingValidity::unknown;
        if(run_<Window||last_.transitioning())return RoutingValidity::mixed;
        return last_.known()?RoutingValidity::settled:RoutingValidity::unknown;
    }
private:
    RoutingContext last_{};
    int run_=0;
};
struct AnalyzerFrameContext {
    std::uint64_t first=0;
    RoutingContext routing{};
    RoutingValidity validity=RoutingValidity::unknown;
    bool current=false;
};

// Diagnostics only. All updates are bounded, lock-free atomic operations;
// none of these counters participates in audio processing or EQ decisions.
struct AnalyzerHealthSnapshot {
    std::uint64_t acceptedSamples = 0;
    std::uint64_t droppedSamples = 0;
    std::uint64_t completedFftFrames = 0;
};

class AnalyzerHealth final {
public:
    void reset() noexcept {
        accepted_.store(0, std::memory_order_relaxed);
        dropped_.store(0, std::memory_order_relaxed);
        frames_.store(0, std::memory_order_relaxed);
    }

    void recordAudioBlock(int requested, int accepted) noexcept {
        if (requested <= 0) return;
        const auto valid = accepted < 0 ? 0 : (accepted > requested ? requested : accepted);
        accepted_.fetch_add(static_cast<std::uint64_t>(valid), std::memory_order_relaxed);
        dropped_.fetch_add(static_cast<std::uint64_t>(requested - valid), std::memory_order_relaxed);
    }

    void recordFftFrame() noexcept {
        frames_.fetch_add(1, std::memory_order_relaxed);
    }

    [[nodiscard]] AnalyzerHealthSnapshot snapshot() const noexcept {
        return {accepted_.load(std::memory_order_relaxed),
                dropped_.load(std::memory_order_relaxed),
                frames_.load(std::memory_order_relaxed)};
    }

private:
    std::atomic<std::uint64_t> accepted_{0}, dropped_{0}, frames_{0};
};

} // namespace scalpel::analysis
