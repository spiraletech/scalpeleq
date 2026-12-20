#pragma once
#include <JuceHeader.h>
#include <cstdint>

// Candidate-only diagnostics. No audio, parameter values, or project paths.
// Never called by processBlock. On failure the last completed phase can
// distinguish a host lock, native window teardown and analyzer join.
namespace scalpel::lifecycle {
inline void trace(const char* phase,const void* instance=nullptr) {
#if JUCE_WINDOWS && defined(SCALPEL_LIFECYCLE_TRACE) && SCALPEL_LIFECYCLE_TRACE
    const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("SCALPEL_PLUS_R10.10_lifecycle.log");
    if(file.getSize()>1024*1024)return;
    file.appendText(juce::Time::getCurrentTime().toISO8601(true)+" instance="+juce::String::toHexString((juce::int64)reinterpret_cast<std::uintptr_t>(instance))+" thread="+juce::String::toHexString((juce::int64)reinterpret_cast<std::uintptr_t>(juce::Thread::getCurrentThreadId()))+" "+juce::String(phase)+"\n",false,false,"\n");
#else
    juce::ignoreUnused(phase,instance);
#endif
}
// Declared before the JUCE bases (or state member) so this marker runs AFTER
// their implicit destructors. No host/window API is invoked.
struct Tail {
    const char* phase;const void* instance;
    Tail(const char* p,const void* id) noexcept:phase(p),instance(id){}
    ~Tail(){trace(phase,instance);}
};
}

