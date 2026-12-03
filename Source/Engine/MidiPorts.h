#pragma once

#include "Modules.h"

/*
    Nodes « Entrées MIDI » et « Sorties MIDI » du rack : une broche par appareil MIDI.

    Les ports (appareils) sont ceux du show, dans un ordre stable (voir ShowGraph) : la broche
    d'un appareil débranché est masquée, ses câbles restent dans le projet et reviennent avec lui.

      Entrées MIDI   « Tous les ports » (broche MIDI normale) : toutes les entrées réunies, comme
                     avant ; puis une sortie par appareil (broches en plus, -2, -3…).
      Sorties MIDI   « Toutes les sorties » (broche MIDI normale) : envoyé à tous les appareils ;
                     puis une entrée par appareil.
*/
namespace rc::modules
{
    class MidiInputsNode : public nodes::BasicNode,
                           public MultiMidiOutput
    {
    public:
        explicit MidiInputsNode (ShowGraph& g) : BasicNode ("Entrées MIDI", 0, 0, false, true), graph (g) {}

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            buffer.clear();
            midi.clear();
            midi.addEvents (graph.getAllMidiInputs(), 0, -1, 0);
        }

        int getNumExtraMidiOutputs() const override                     { return graph.getNumMidiInputPorts(); }
        juce::String getExtraMidiOutputName (int k) const override      { return graph.getMidiInputPortName (k); }
        juce::String getMainMidiOutputName() const override             { return rc::tr ("Tous les ports"); }
        bool isExtraMidiOutputActive (int k) const override             { return graph.isMidiInputPortActive (k); }
        const juce::MidiBuffer& getExtraMidiOutput (int k) const override   { return graph.getMidiInputPort (k); }

    private:
        ShowGraph& graph;
    };

    //==========================================================================
    class MidiOutputsNode : public nodes::BasicNode,
                            public MultiMidiInput
    {
    public:
        explicit MidiOutputsNode (ShowGraph& g) : BasicNode ("Sorties MIDI", 0, 0, true, false), graph (g)
        {
            for (auto& b : extraIn)
                b.ensureSize (2048);
        }

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            buffer.clear();

            // Chaque appareil reçoit la broche commune et la sienne ; ShowGraph les envoie après le graphe.
            auto count = juce::jmin (graph.getNumMidiOutputPorts(), (int) ShowGraph::maxMidiPorts);

            for (int k = 0; k < count; ++k)
            {
                auto& port = graph.getMidiOutputPort (k);
                port.addEvents (midi, 0, -1, 0);
                port.addEvents (extraIn[(size_t) k], 0, -1, 0);
            }

            for (auto& b : extraIn)
                b.clear();

            midi.clear();
        }

        int getNumExtraMidiInputs() const override                      { return graph.getNumMidiOutputPorts(); }
        juce::String getExtraMidiInputName (int k) const override       { return graph.getMidiOutputPortName (k); }
        juce::String getMainMidiInputName() const override              { return rc::tr ("Toutes les sorties"); }
        bool isExtraMidiInputActive (int k) const override              { return graph.isMidiOutputPortActive (k); }

        void receiveExtraMidi (int index, const juce::MidiBuffer& messages) override
        {
            if (juce::isPositiveAndBelow (index, (int) ShowGraph::maxMidiPorts))
                extraIn[(size_t) index].addEvents (messages, 0, -1, 0);
        }

    private:
        ShowGraph& graph;
        std::array<juce::MidiBuffer, ShowGraph::maxMidiPorts> extraIn;
    };
}
