#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>

// Audio-thread state. Encode the sounding pitch classes and lowest pitch in
// one word so the worker can analyse sample-timed notes without copying MIDI.
class MidiNotes {
public:
    bool observe(const juce::MidiMessage& message) {
        const int channel=message.getChannel();
        if(channel==0) return false;
        auto& state=channels[static_cast<size_t>(channel-1)];
        if(message.isNoteOn()) {
            auto& note=state.notes[static_cast<size_t>(message.getNoteNumber())];
            note.held=std::min(255,note.held+1); note.sustained=false;
            return true;
        }
        if(message.isNoteOff()) {
            auto& note=state.notes[static_cast<size_t>(message.getNoteNumber())];
            if(note.held>0 && --note.held==0) note.sustained=state.pedal;
        } else if(message.isController()) {
            switch(message.getControllerNumber()) {
                case 64:
                    state.pedal=message.getControllerValue()>=64;
                    if(!state.pedal) for(auto& note:state.notes) note.sustained=false;
                    break;
                case 120: state.notes={}; break;
                case 121:
                    state.pedal=false;
                    for(auto& note:state.notes) note.sustained=false;
                    break;
                case 123:
                    for(auto& note:state.notes) if(note.held>0) {
                        note.held=0; note.sustained=state.pedal;
                    }
                    break;
                default: break;
            }
        }
        return false;
    }

    std::uint16_t pitches() const {
        unsigned mask=0,bass=0;
        for(size_t pitch=0;pitch<128;++pitch)
            for(const auto& channel:channels) {
                const auto& note=channel.notes[pitch];
                if(note.held==0 && !note.sustained) continue;
                const auto pitchClass=static_cast<unsigned>(pitch%12);
                if(mask==0) bass=pitchClass;
                mask|=1u<<pitchClass;
                break;
            }
        return static_cast<std::uint16_t>(mask | (bass<<12));
    }
private:
    struct Note { int held=0; bool sustained=false; };
    struct Channel { std::array<Note,128> notes{}; bool pedal=false; };
    std::array<Channel,16> channels{};
};
