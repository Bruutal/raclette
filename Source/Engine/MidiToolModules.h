#pragma once

#include "Modules.h"

/*
    Petits modules MIDI du rack : Volume vers CC, Vélocité vers CC, MIDI comp.
    Tous leurs réglages sont des paramètres ordinaires (MIDI learn, snapshots, automation).
*/
namespace ls::modules
{
    //==========================================================================
    /** Volume vers CC : le niveau de l'audio entrant pilote un CC.

          niveau     crête du signal, lissée (constante de temps « Lissage »), en dB, ramenée
                     à 0..100 % entre « Plancher » (dB) et 0 dB, après le gain d'entrée ;
          envoi      au plus « Envois / s » messages par seconde, seulement si le niveau a varié
                     d'au moins « Seuil » % depuis le dernier envoi, et si la valeur du CC change ;
          valeur     entre « Sortie min » et « Sortie max » (min > max : sens inversé). */
    class VolumeToCcModule : public ModuleNode
    {
    public:
        VolumeToCcModule (ShowGraph&, const juce::String& nodeId);

        void prepareToPlay (double sampleRate, int) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;

        // Affichage
        std::atomic<float> level { 0.0f };    // 0..1
        std::atomic<int> lastValue { -1 };

        juce::AudioParameterInt *cc = nullptr, *channel = nullptr, *outMin = nullptr, *outMax = nullptr;
        juce::AudioParameterFloat *rate = nullptr, *smoothing = nullptr, *threshold = nullptr,
                                  *inputGain = nullptr, *floorDb = nullptr;

    private:
        double sampleRate = 48000.0;
        float envelope = 0.0f, lastSentLevel = -1.0f;
        double sinceLastSend = 1.0e9;
    };

    //==========================================================================
    /** Vélocité vers CC : chaque note jouée est remplacée par un CC qui vaut sa vélocité.
        Les note-off disparaissent ; le reste (CC, PC…) passe tel quel. */
    class VelocityToCcModule : public ModuleNode
    {
    public:
        VelocityToCcModule (ShowGraph&, const juce::String& nodeId);
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    private:
        juce::AudioParameterInt *cc = nullptr, *channel = nullptr;
        juce::MidiBuffer output;
    };

    //==========================================================================
    /** MIDI comp : la vélocité des notes passe par une courbe.

          sortie = plancher + (plafond - plancher) × (vélocité / 127) ^ g,  g = 4 ^ (-courbe / 100)
          courbe > 0 : logarithmique (les nuances faibles remontent) ;
          courbe < 0 : exponentielle (seules les notes fortes sortent fort).
        Le reste (note-off, CC…) passe tel quel. */
    class MidiCompModule : public ModuleNode
    {
    public:
        MidiCompModule (ShowGraph&, const juce::String& nodeId);

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;

        /** Vélocité de sortie pour une vélocité d'entrée (1..127), avec les réglages actuels. */
        int map (int velocity) const;

        std::atomic<int> lastIn { -1 }, lastOut { -1 };   // affichage

        juce::AudioParameterFloat* curve = nullptr;
        juce::AudioParameterInt *floorVelocity = nullptr, *ceilingVelocity = nullptr;

    private:
        juce::MidiBuffer output;
    };
}
