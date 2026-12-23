#include "TraceWorker.h"
TraceWorker::TraceWorker():Thread("Chord and tempo analysis"),speechThread(*this) { startThread(); speechThread.startThread(); }
TraceWorker::~TraceWorker() { cancelled=true; signalThreadShouldExit(); speechThread.signalThreadShouldExit(); waitForThreadToExit(-1); speechThread.waitForThreadToExit(-1); }
void TraceWorker::requestModel(const juce::String& path,int language) {
    { const std::lock_guard<std::mutex> guard(modelLock); requestedModel=path; }
    requestedLanguage=language; modelReady=false; modelRequested=true;
}
void TraceWorker::SpeechThread::run() {
    SpeechEngine engine; auto job=std::make_unique<SpeechJob>();
    while(!threadShouldExit()) {
        if(owner.modelRequested.exchange(false)) {
            juce::String path; { const std::lock_guard<std::mutex> guard(owner.modelLock); path=owner.requestedModel; }
            owner.speechBusy=true; owner.setStatus("Loading local transcription model...");
            const bool cohere=path==SpeechEngine::cohereId;
            const bool loaded=cohere?engine.loadCohere(owner.cancelled):engine.load(path); const bool ready=loaded && engine.supportsLanguage(owner.requestedLanguage.load()==1?"nl":"en"); owner.modelReady=ready; owner.speechBusy=false;
            owner.setStatus(cohere && !ready?"Cohere unavailable - run scripts/install-cohere-mac.sh and reselect Cohere":ready?"Local lyrics ready - best results with a clean vocal input":loaded?"Dutch requires a multilingual model (ggml-base.bin); this model is English-only":"Model unavailable - choose a valid ggml Whisper model");
        }
        if(!owner.jobs.pop(*job)) { wait(15); continue; }
        if(job->generation!=owner.generation.load() || !engine.ready()) continue;
        if(!engine.supportsLanguage(job->language==1?"nl":"en")) { owner.setStatus("Dutch requires a multilingual model - select ggml-base.bin"); continue; }
        double energy=0; for(int i=job->skip;i<job->count;++i) energy+=job->samples[static_cast<size_t>(i)]*job->samples[static_cast<size_t>(i)];
        if(energy/juce::jmax(1,job->count-job->skip)<1.e-6) continue;
        owner.speechBusy=true; owner.setStatus("Transcribing locally - sung words may need correction");
        const auto words=engine.transcribe(job->samples.data(),job->count,owner.cancelled,job->language==1?"nl":"en");
        if(!engine.ready()) {
            owner.modelReady=false;
            owner.speechBusy=false;
            owner.setStatus("Cohere worker stopped - reselect Cohere to retry");
            continue;
        }
        if(job->generation==owner.generation.load()) {
            for(const auto& word:words) {
                const int sample=juce::jlimit(0,job->count-1,static_cast<int>(word.seconds*16000));
                if(sample<job->skip || job->stampCount==0) continue;
                int stamp=0; while(stamp+1<job->stampCount && job->stamps[static_cast<size_t>(stamp+1)].sample<=sample) ++stamp;
                const auto& location=job->stamps[static_cast<size_t>(stamp)]; auto grid=location.grid;
                const double delta=(sample-location.sample)/16000.; grid.quarter+=delta*grid.bpm/60.;
                owner.document.word(grid,location.seconds+delta,word.text,job->generation,job->pass);
            }
        }
        owner.speechBusy=false; owner.setStatus("Local lyrics ready - review words and chord guesses before export");
    }
}
void TraceWorker::run() {
    auto packet=std::make_unique<AudioCapture>(); auto speech=std::make_unique<SpeechJob>();
    std::array<float,music::fftSize> left{},right{};
    music::ChordDetector detector; music::TempoEstimator tempo;
    int filled=0,hop=0,energySamples=0,stable=0;
    double analysisPhase=0,speechPhase=0,energy=0,quarter=0,bpm=120,lastEnd=-1;
    double filterL=0,filterR=0,filterV=0,lastHint=120;
    music::Grid grid;
    unsigned activeGeneration=0,pass=0,lastHintRevision=0;
    int lastMode=-1,lastLanguage=-1;
    std::string previousChord;
    bool wasPlaying=false,heardAudio=false;
    double previousEnergy=0;
    music::Grid midiBeatGrid;
    double midiBeatSeconds=0;
    bool midiBeatOpen=false;
    std::map<std::string,int> midiVotes;
    std::uint16_t lastPitches=0;
    int* midiVote=nullptr;
    auto flushMidi=[&] {
        if(!midiBeatOpen) return;
        const auto best=std::max_element(midiVotes.begin(),midiVotes.end(),
            [](const auto& a,const auto& b) { return a.second<b.second; });
        document.chord(midiBeatGrid,midiBeatSeconds,
            best==midiVotes.end()?juce::String{}:juce::String(best->first),activeGeneration);
        midiBeatOpen=false; midiVotes.clear(); midiVote=nullptr; lastPitches=0;
    };
    auto flush=[&](bool retain) {
        if(speech->count>speech->skip && speech->count>=16000) {
            speech->generation=activeGeneration; speech->pass=pass;
            if(!jobs.push(*speech)) ++dropped;
        }
        if(retain) {
            const int keep=32000,offset=speech->count-keep;
            std::move(speech->samples.begin()+offset,speech->samples.begin()+speech->count,speech->samples.begin());
            int stamps=0;
            for(int i=0;i<speech->stampCount;++i) if(speech->stamps[static_cast<size_t>(i)].sample>=offset) {
                auto s=speech->stamps[static_cast<size_t>(i)]; s.sample-=offset; speech->stamps[static_cast<size_t>(stamps++)]=s;
            }
            speech->stampCount=stamps; speech->count=keep; speech->skip=keep;
        } else { speech->count=0; speech->stampCount=0; speech->skip=0; }
    };
    while(!threadShouldExit()) {
        if(!audio.pop(*packet)) {
            if(finishRequested.exchange(false)) { if(wasPlaying) { flush(false); flushMidi(); } wasPlaying=false; capturing=false; usingMidi=false; }
            wait(5); continue;
        }
        capturing=packet->playing;
        usingMidi=packet->midi;
        usingHost=packet->mode==2 && packet->host.fromHost;
        if(packet->mode==2 && !packet->host.fromHost) { packet->mode=1; packet->hint=packet->host.bpm; }
        if(packet->generation!=generation.load()) continue;
        if(packet->generation!=activeGeneration) {
            midiBeatOpen=false; midiVotes.clear(); midiVote=nullptr; lastPitches=0;
            activeGeneration=packet->generation; speech->count=speech->skip=speech->stampCount=0;
            quarter=0; bpm=packet->hint; lastEnd=-1; filled=hop=stable=energySamples=0; energy=0; previousChord.clear(); tempo.reset();
            analysisPhase=speechPhase=filterL=filterR=filterV=0; grid={}; heardAudio=false; previousEnergy=0;
        }
        if(!packet->playing) { if(wasPlaying) { flush(false); flushMidi(); } wasPlaying=false; continue; }
        if(lastLanguage!=packet->language) { if(lastLanguage>=0) flush(false); speech->language=packet->language; lastLanguage=packet->language; }
        const bool seek=lastEnd>=0 && std::abs(packet->seconds-lastEnd)>.02;
        const bool restarted=!wasPlaying || seek;
        if(seek) { flush(false); flushMidi(); filled=hop=stable=energySamples=0; energy=previousEnergy=0; previousChord.clear(); tempo.reset(); analysisPhase=speechPhase=filterL=filterR=filterV=0; }
        if(restarted) { ++pass; speech->count=speech->skip=speech->stampCount=0; }
        wasPlaying=true;
        const auto known=document.positionAt(packet->seconds);
        const auto knownEnd=document.positionAt(packet->seconds+packet->count/packet->rate);
        const bool mappedTiming=packet->mode!=2 && known && (restarted || knownEnd.has_value());
        if(packet->mode==2 && packet->host.fromHost) grid=packet->host;
        else if(mappedTiming) {
            grid=*known; bpm=grid.bpm; quarter=grid.quarter; heardAudio=true;
            detectedBpm=grid.bpm; detectedNumerator=grid.numerator;
        } else {
            if(restarted && !known) {
                grid=document.continuation();
                if(!document.snapshot().empty()) { quarter=grid.quarter; bpm=grid.bpm; }
            }
            grid.quarter=quarter; grid.bpm=bpm; grid.fromHost=false;
            const int desiredBeats=packet->mode==1 || detectedNumerator.load()==0?packet->host.numerator:detectedNumerator.load();
            const int desiredUnit=packet->mode==1 || detectedNumerator.load()==0?packet->host.denominator:4;
            if((desiredBeats!=grid.numerator || desiredUnit!=grid.denominator) && music::beatNumber(grid)==0) {
                const auto number=music::barNumber(grid);
                grid.originQuarter=grid.originQuarter+(number-grid.originBar)*grid.barLength(); grid.originBar=number;
                grid.numerator=desiredBeats; grid.denominator=desiredUnit;
            }
        }
        if(restarted && known) { currentBar=static_cast<int>(music::barNumber(grid)); ++focusRevision; }
        if(!mappedTiming) {
            if(packet->mode==1 && (std::abs(packet->hint-lastHint)>.1 || packet->hintRevision!=lastHintRevision || lastMode!=1)) { bpm=packet->hint; grid.bpm=bpm; }
            lastHint=packet->hint; lastHintRevision=packet->hintRevision; lastMode=packet->mode;
        }
        if(packet->midi) heardAudio=true;
        else flushMidi();
        if(!heardAudio && packet->mode!=2) {
            double level=0; for(int i=0;i<packet->count;++i) level+=packet->left[static_cast<size_t>(i)]*packet->left[static_cast<size_t>(i)]+packet->right[static_cast<size_t>(i)]*packet->right[static_cast<size_t>(i)]+packet->vocal[static_cast<size_t>(i)]*packet->vocal[static_cast<size_t>(i)];
            if(level/juce::jmax(1,packet->count)<1.e-7) { lastEnd=packet->seconds+packet->count/packet->rate; continue; }
            heardAudio=true;
        }
        document.touch(grid,packet->seconds,activeGeneration,mappedTiming && knownEnd?0.:packet->count/packet->rate);
        const double coefficient=1.-std::exp(-2*music::pi*4500./packet->rate);
        auto finite=[](float value) { return std::isfinite(value)?value:0.f; };
        for(int i=0;i<packet->count;++i) {
            const double seconds=packet->seconds+i/packet->rate;
            if(packet->midi) {
                if(!midiBeatOpen || music::barNumber(grid)!=music::barNumber(midiBeatGrid)
                    || music::beatNumber(grid)!=music::beatNumber(midiBeatGrid)) {
                    flushMidi();
                    midiBeatOpen=true; midiBeatGrid=grid; midiBeatSeconds=seconds;
                }
                const auto pitches=packet->pitches[static_cast<size_t>(i)];
                if(pitches!=lastPitches) {
                    const auto name=music::midiChord(pitches);
                    midiVote=name.empty()?nullptr:&midiVotes[name];
                    lastPitches=pitches;
                }
                if(midiVote) ++*midiVote;
            }
            filterL+=coefficient*(finite(packet->left[static_cast<size_t>(i)])-filterL);
            filterR+=coefficient*(finite(packet->right[static_cast<size_t>(i)])-filterR);
            filterV+=coefficient*(finite(packet->vocal[static_cast<size_t>(i)])-filterV);
            speechPhase+=16000./packet->rate;
            while(speechPhase>=1.) {
                speechPhase-=1.;
                if(speech->count%1600==0 && speech->stampCount<96) speech->stamps[static_cast<size_t>(speech->stampCount++)]={speech->count,seconds,grid};
                speech->samples[static_cast<size_t>(speech->count++)]=static_cast<float>(filterV);
                if(speech->count==128000) flush(true);
            }
            analysisPhase+=music::analysisRate/packet->rate;
            while(analysisPhase>=1.) {
                analysisPhase-=1.; left[static_cast<size_t>(filled)]=static_cast<float>(filterL); right[static_cast<size_t>(filled)]=static_cast<float>(filterR); ++filled;
                energy+=(filterL*filterL+filterR*filterR)*.5;
                if(++energySamples==256) {
                    const double currentEnergy=energy/256;
                    tempo.push(currentEnergy);
                    if(!mappedTiming && packet->mode!=2 && currentEnergy>1.e-6 && currentEnergy>previousEnergy*1.8) {
                        const double beat=(grid.quarter-grid.originQuarter)/grid.beatLength();
                        const double error=std::round(beat)-beat;
                        if(std::abs(error)<.2) grid.quarter+=error*grid.beatLength()*.15;
                    }
                    previousEnergy=currentEnergy; energy=0; energySamples=0;
                }
                if(filled==music::fftSize) {
                    if(!packet->midi) {
                        auto chord=detector.analyse(left,right);
                        if(chord.name==previousChord && !chord.name.empty()) ++stable; else { previousChord=chord.name; stable=1; }
                        auto centre=grid; centre.quarter-=music::fftSize*.5/music::analysisRate*grid.bpm/60.;
                        if(stable>=2 && centre.quarter>=0) document.chord(centre,seconds-music::fftSize*.5/music::analysisRate,juce::String(chord.name),activeGeneration);
                    }
                    std::move(left.begin()+1024,left.end(),left.begin()); std::move(right.begin()+1024,right.end(),right.begin()); filled=music::fftSize-1024;
                    if(++hop%12==0 && packet->mode!=2 && !mappedTiming) {
                        const double candidate=tempo.estimate(packet->mode==1?packet->hint:bpm);
                        if(candidate>0) { bpm=bpm*.8+candidate*.2; detectedBpm=bpm; }
                        if(packet->mode==0) {
                            const int beats=tempo.meter(bpm);
                            // Adopt a changed meter at a measure boundary, preserving bar numbering.
                            if(beats>0 && music::beatNumber(grid)==0) {
                                const auto number=music::barNumber(grid);
                                grid.originQuarter=grid.originQuarter+(number-grid.originBar)*grid.barLength(); grid.originBar=number;
                                grid.numerator=beats; grid.denominator=4; detectedNumerator=beats;
                            }
                        }
                    }
                }
            }
            grid.quarter+=grid.bpm/(60.*packet->rate);
            quarter=grid.quarter;
        }
        currentBar=static_cast<int>(music::barNumber(grid));
        lastEnd=packet->seconds+packet->count/packet->rate;
    }
}
