#pragma once
#include <JuceHeader.h>

// Candidate-only diagnostics. No audio, parameter values, or project paths.
// Never called by processBlock. On failure the last completed phase can
// distinguish a host lock, native window teardown and analyzer join.
namespace scalpel::lifecycle {
inline void trace(const char* phase) {
#if JUCE_WINDOWS && defined(SCALPEL_LIFECYCLE_TRACE) && SCALPEL_LIFECYCLE_TRACE
    const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("SCALPEL_PLUS_R10.7_lifecycle.log");
    if(file.getSize()>1024*1024)return;
    file.appendText(juce::Time::getCurrentTime().toISO8601(true)+" "+juce::String(phase)+"\n",false,false,"\n");
#else
    juce::ignoreUnused(phase);
#endif
}
}
