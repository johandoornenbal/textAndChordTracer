#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
struct RecognisedWord { double seconds=0; juce::String text; };
class CohereClient;
class SpeechEngine {
public:
    SpeechEngine();
    ~SpeechEngine();
    bool loadCohere(const std::atomic<bool>& cancelled);
    static constexpr auto cohereId="cohere-transcribe";
    bool load(const juce::String& path);
    std::vector<RecognisedWord> transcribe(const float* samples,int count,std::atomic<bool>& cancelled,const juce::String& language);
    bool supportsLanguage(const juce::String& language) const;
    bool ready() const;
private:
    std::unique_ptr<CohereClient> cohere;
    void* context=nullptr;
};
