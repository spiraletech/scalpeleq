#pragma once
#include "ScalpelVisualFeatureFrame.h"

#include <atomic>
#include <chrono>
#include <array>
#include <algorithm>
#include <cstddef>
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
                               bool known,bool transition,std::uint64_t revision,bool input=false) noexcept {
        return { (revision<<16) | (static_cast<std::uint64_t>(projection)&3u)
            | ((static_cast<std::uint64_t>(master)&3u)<<2)
            | ((static_cast<std::uint64_t>(solo)&127u)<<4)
            | (known?1ull<<11:0) | (transition?1ull<<12:0) | (input?1ull<<13:0) };
    }
    int projection() const noexcept {return static_cast<int>(token&3u);}
    int master() const noexcept {return static_cast<int>((token>>2)&3u);}
    unsigned soloMask() const noexcept {return static_cast<unsigned>((token>>4)&127u);}
    bool known() const noexcept {return (token&(1ull<<11))!=0;}
    bool transitioning() const noexcept {return (token&(1ull<<12))!=0;}
    bool input() const noexcept {return (token&(1ull<<13))!=0;}
    std::uint64_t revision() const noexcept {return token>>16;}
};
template<int Window> class RoutingWindow {
    static_assert(Window>0);
public:
    void reset() noexcept {*this={};}
    void accept(RoutingContext value,bool gap) noexcept {
        // Geometry revisions remain mixed for measurement provenance, but
        // do not interrupt a continuous post-DSP display in the same route.
        if(gap||displayRun_==0||(value.token&0xffffu)!=(last_.token&0xffffu))displayRun_=1;
        else if(displayRun_<Window)++displayRun_;
        if(gap||run_==0||value.token!=last_.token)run_=1;
        else if(run_<Window)++run_;
        last_=value;
    }
    RoutingContext latest() const noexcept {return last_;}
    bool continuousLayoutMotion() const noexcept {
        return run_<Window&&displayRun_==Window&&last_.known()&&!last_.transitioning();
    }
    RoutingValidity validity() const noexcept {
        if(run_==0)return RoutingValidity::unknown;
        if(run_<Window||last_.transitioning())return RoutingValidity::mixed;
        return last_.known()?RoutingValidity::settled:RoutingValidity::unknown;
    }
private:
    RoutingContext last_{};
    int run_=0,displayRun_=0;
};
// Latest accepted layout only. A delayed frame must match its exact revision
// or decline layout-dependent interpretation. All words are atomic; the
// sequentially consistent odd/even sequence prevents torn snapshots.
struct AnalyzerLayout {
    std::array<float,14> bounds{};
    unsigned topology=0;
    template<class Model> static AnalyzerLayout from(const Model& model) noexcept {
        AnalyzerLayout out;
        for(unsigned i=0;i<7;++i){
            const auto& b=model.bands[i];
            out.bounds[2*i]=static_cast<float>(b.left);
            out.bounds[2*i+1]=static_cast<float>(b.right);
            out.topology|=((b.present?1u:0u)|(static_cast<unsigned>(b.domain)<<1))<<(3*i);
        }
        return out;
    }
    bool operator==(const AnalyzerLayout&) const noexcept=default;
};
class AnalyzerLayoutPublication {
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
public:
    void reset() noexcept { sequence_.store(0); }
    void publish(std::uint64_t revision,const AnalyzerLayout& value) noexcept {
        sequence_.store(revision*2-1);
        for(unsigned i=0;i<14;++i)bounds_[i].store(value.bounds[i]);
        topology_.store(value.topology);
        sequence_.store(revision*2);
    }
    bool read(std::uint64_t revision,AnalyzerLayout& value) const noexcept {
        if(revision==0||sequence_.load()!=revision*2)return false;
        AnalyzerLayout next;
        for(unsigned i=0;i<14;++i)next.bounds[i]=bounds_[i].load();
        next.topology=topology_.load();
        if(sequence_.load()!=revision*2)return false;
        value=next;return true;
    }
private:
    std::atomic<std::uint64_t> sequence_{0};
    std::array<std::atomic<float>,14> bounds_{};
    std::atomic<unsigned> topology_{0};
};
struct AnalyzerFrameContext {
    std::uint64_t first=0;
    RoutingContext routing{};
    RoutingValidity validity=RoutingValidity::unknown;
    bool current=false;
    AnalyzerLayout layout{};
    bool layoutKnown=false;
    std::uint64_t epoch=0;
    bool continuousLayoutMotion=false; // display permission, never settled measurement
    double publicationSeconds=-1.;
    scalpel::visualfeatures::Frame visualFeatures{}; // paired with this exact FFT window
};
// Presentation compatibility is not a claim of settled routing. Unknown
// legacy/bypassed frames may be displayed only without a SOLO audition.
inline bool analyzerDisplayCompatible(const AnalyzerFrameContext& frame,unsigned requestedSolo) noexcept {
    if(!frame.current||(frame.validity==RoutingValidity::mixed&&!frame.continuousLayoutMotion)||
       frame.routing.transitioning()||frame.routing.soloMask()!=requestedSolo)return false;
    return frame.validity==RoutingValidity::settled ||
        (frame.continuousLayoutMotion&&frame.routing.known()) ||
        (frame.validity==RoutingValidity::unknown&&requestedSolo==0);
}

// Fixed-memory SPSC transport. Descriptor release publishes both audio and
// metadata; consumer release returns storage only after reading the payload.
// reset() is legal only when producer and consumer are quiescent.
template<std::size_t Samples,std::size_t Descriptors>
class CompactAnalyzerTransport {
    static_assert(Samples>0 && (Samples&(Samples-1))==0);
    static_assert(Descriptors>0 && (Descriptors&(Descriptors-1))==0);
    static_assert(Samples<=0x7fffffff);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    struct Span {
        std::uint64_t first=0, sampleStart=0;
        RoutingContext routing{};
        std::uint32_t count=0;
    };
    static_assert(sizeof(Span)==32);
public:
    static constexpr std::size_t payloadBytes=2*Samples*sizeof(float)+Descriptors*sizeof(Span);
    void reset() noexcept {
        position_=sampleWrite_=descriptorWrite_=descriptorRead_=0;
        sampleRead_.store(0,std::memory_order_relaxed);
        descriptorReleased_.store(0,std::memory_order_relaxed);
        descriptorPublished_.store(0,std::memory_order_relaxed);
        lossEnd_.store(0,std::memory_order_relaxed);
    }
    // Producer-only deliberate discontinuity; invalidate every older FFT window.
    // Does not report an intentional suspension/source switch as queue overflow.
    void skip(int count) noexcept {
        if(count<=0)return;
        position_+=static_cast<std::uint64_t>(count);
        lossEnd_.store(position_,std::memory_order_release);
    }
    int push(const float* left,const float* right,int requested,RoutingContext routing) noexcept {
        if(requested<=0)return 0;
        const auto first=position_;
        position_+=static_cast<std::uint64_t>(requested);
        const auto released=descriptorReleased_.load(std::memory_order_acquire);
        const auto read=sampleRead_.load(std::memory_order_acquire);
        const auto space=Samples-(sampleWrite_-read);
        const auto accepted=descriptorWrite_-released<Descriptors?
            std::min<std::uint64_t>(static_cast<std::uint64_t>(requested),space):0;
        // Loss is visible even if no new descriptor can be committed.
        if(accepted<static_cast<std::uint64_t>(requested))
            lossEnd_.store(position_,std::memory_order_release);
        if(accepted==0)return 0;
        for(std::uint64_t i=0;i<accepted;++i){
            const auto j=static_cast<std::size_t>((sampleWrite_+i)&(Samples-1));
            left_[j]=left[i];right_[j]=right[i];
        }
        spans_[static_cast<std::size_t>(descriptorWrite_&(Descriptors-1))]=
            {first,sampleWrite_,routing,static_cast<std::uint32_t>(accepted)};
        sampleWrite_+=accepted;
        descriptorPublished_.store(++descriptorWrite_,std::memory_order_release);
        return static_cast<int>(accepted);
    }
    template<class Consumer> bool consume(Consumer&& consumer) noexcept {
        if(descriptorRead_==descriptorPublished_.load(std::memory_order_acquire))return false;
        const auto span=spans_[static_cast<std::size_t>(descriptorRead_&(Descriptors-1))];
        for(std::uint32_t i=0;i<span.count;++i){
            const auto j=static_cast<std::size_t>((span.sampleStart+i)&(Samples-1));
            consumer(left_[j],right_[j],span.first+i,span.routing);
        }
        sampleRead_.store(span.sampleStart+span.count,std::memory_order_release);
        descriptorReleased_.store(++descriptorRead_,std::memory_order_release);
        return true;
    }
    std::uint64_t lossEnd() const noexcept {return lossEnd_.load(std::memory_order_acquire);}
private:
    std::array<float,Samples> left_{},right_{};
    std::array<Span,Descriptors> spans_{};
    std::uint64_t position_=0,sampleWrite_=0,descriptorWrite_=0; // producer
    std::uint64_t descriptorRead_=0; // consumer
    std::atomic<std::uint64_t> sampleRead_{0},descriptorReleased_{0},descriptorPublished_{0},lossEnd_{0};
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
