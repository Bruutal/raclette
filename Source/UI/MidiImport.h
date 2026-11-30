#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "../Model/Show.h"

namespace ls::midiimport
{
    inline bool isMidiFile (const juce::File& file)
    {
        return file.hasFileExtension ("mid;midi;smf");
    }

    struct Result
    {
        bool ok = false;
        midi::Content content;
        double lengthBeats = 0.0;   // arrondi à la mesure de 4 temps supérieure
    };

    /** Lit un fichier MIDI standard : toutes les pistes et tous les canaux sont fusionnés
        (la piste MIDI de LiveStage a un seul canal de sortie). Notes, CC et Program Change
        sont gardés ; le tempo du fichier est ignoré : les positions sont lues en temps,
        et la chanson impose son propre tempo. */
    inline Result read (const juce::File& file)
    {
        Result result;
        juce::FileInputStream stream (file);
        juce::MidiFile midiFile;

        if (! stream.openedOk() || ! midiFile.readFrom (stream))
            return result;

        auto format = midiFile.getTimeFormat();

        // Fichiers en SMPTE (rares) : conversion via les secondes, à 120 BPM.
        if (format <= 0)
            midiFile.convertTimestampTicksToSeconds();

        auto toBeats = [format] (double timestamp)
        {
            return format > 0 ? timestamp / (double) format : timestamp * 2.0;
        };

        double end = 0.0;

        for (int t = 0; t < midiFile.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence sequence (*midiFile.getTrack (t));
            sequence.updateMatchedPairs();

            for (int i = 0; i < sequence.getNumEvents(); ++i)
            {
                auto* holder = sequence.getEventPointer (i);
                auto& message = holder->message;
                auto beat = toBeats (message.getTimeStamp());

                if (message.isNoteOn())
                {
                    midi::Note note;
                    note.beat = beat;
                    note.pitch = message.getNoteNumber();
                    note.velocity = juce::jlimit (1, 127, (int) message.getVelocity());

                    auto offBeat = holder->noteOffObject != nullptr ? toBeats (holder->noteOffObject->message.getTimeStamp())
                                                                    : beat + 0.25;
                    note.length = juce::jmax (1.0 / 64.0, offBeat - beat);
                    result.content.notes.push_back (note);
                    end = juce::jmax (end, beat + note.length);
                }
                else if (message.isController())
                {
                    result.content.controls.push_back ({ beat, message.getControllerNumber(), message.getControllerValue() });
                    end = juce::jmax (end, beat);
                }
                else if (message.isProgramChange())
                {
                    result.content.controls.push_back ({ beat, midi::programChange, message.getProgramChangeNumber() });
                    end = juce::jmax (end, beat);
                }
            }
        }

        result.content.sort();
        result.lengthBeats = juce::jmax (4.0, std::ceil (end / 4.0 - 1.0e-9) * 4.0);
        result.ok = true;
        return result;
    }
}
