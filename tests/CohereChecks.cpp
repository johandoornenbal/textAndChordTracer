#include "../Source/CohereClient.h"

int main(int argc,char** argv) {
    if(argc!=3) return 1;
    std::atomic<bool> cancelled{false};
    CohereClient client;
    if(!client.start(juce::File(argv[1]),juce::File(argv[2]),cancelled)) return 2;
    std::vector<float> samples(128000);
    samples[42]=.25f;
    for(juce::String language:{"en","nl"}) {
        auto result=client.recognise(samples.data(),128000,language,cancelled);
        auto* segments=result.getArray();
        if(!segments || segments->size()!=1) return 3;
        const auto& segment=segments->getReference(0);
        if(segment["text"].toString()!=(language=="en"?"my song":"mijn lied")
           || int(segment["start"])!=1 || int(segment["end"])!=3) return 4;
    }
    cancelled=true;
    client.recognise(samples.data(),128000,"en",cancelled);
    return client.running()?5:0;
}
