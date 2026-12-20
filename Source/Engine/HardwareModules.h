#pragma once

#include "Modules.h"
#include "ShowGraph.h"

/*
    Modules hardware : des « tuyaux » vers / depuis les entrées et sorties de l'interface, à poser
    où l'on veut dans le rack. Chacun montre les ports choisis (Configurer…), dans l'ordre choisi,
    doublons permis (la même entrée peut alimenter deux chaînes, la même sortie recevoir deux
    nodes). Les nodes fixes Entrées / Sorties restent ; ces modules s'y ajoutent.

    Coût : quasi nul.
      Audio    passe-plat (le signal n'est pas recopié par le module) ; ShowEngine le relie en
               coulisse à la node fixe Entrées audio (canal choisi -> broche k) ou Sorties audio
               (broche k -> canal choisi). Ces câbles cachés ne sont pas dans le modèle.
      MIDI     lit / écrit directement les tampons par appareil de ShowGraph, déjà remplis pour
               les nodes Entrées / Sorties MIDI.

    Un port absent (canal désactivé, appareil débranché) garde sa broche, muette.
    Les ports sont résolus (nom -> indice) à la création ; ShowEngine recrée le module quand cette
    résolution change (signature).
*/
namespace rc::modules
{
    /** Audio : N broches, passe-plat (entrée k -> sortie k). Les broches cachées côté interface
        (entrées d'un module d'entrée, sorties d'un module de sortie) ne servent qu'aux câbles internes. */
    class HardwareAudioNode : public nodes::BasicNode
    {
    public:
        HardwareAudioNode (const juce::String& name, int numPorts)
            : BasicNode (name, numPorts, numPorts, false, false) {}

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer& midi) override   { midi.clear(); }
    };

    //==========================================================================
    /** Entrées MIDI choisies. Broche normale : tous les ports choisis réunis (ou le seul choisi) ;
        à partir de deux ports, une broche en plus par port. */
    class HardwareMidiInputNode : public nodes::BasicNode,
                                  public MultiMidiOutput
    {
    public:
        HardwareMidiInputNode (ShowGraph& g, const juce::String& name, juce::StringArray portNames, std::vector<int> portIndices)
            : BasicNode (name, 0, 0, false, true), graph (g), names (std::move (portNames)), indices (std::move (portIndices))
        {
            for (auto index : indices)
                if (index >= 0 && std::find (unique.begin(), unique.end(), index) == unique.end())
                    unique.push_back (index);   // réunion sans doublon (un port choisi deux fois n'est pas joué deux fois)
        }

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            buffer.clear();
            midi.clear();

            for (auto index : unique)
                midi.addEvents (graph.getMidiInputPort (index), 0, -1, 0);
        }

        int getNumExtraMidiOutputs() const override                 { return names.size() > 1 ? names.size() : 0; }
        juce::String getExtraMidiOutputName (int k) const override  { return names[k]; }
        juce::String getMainMidiOutputName() const override         { return names.size() == 1 ? names[0] : rc::tr ("Tous"); }

        const juce::MidiBuffer& getExtraMidiOutput (int k) const override
        {
            auto index = juce::isPositiveAndBelow (k, (int) indices.size()) ? indices[(size_t) k] : -1;
            return index >= 0 ? graph.getMidiInputPort (index) : silence;
        }

    private:
        ShowGraph& graph;
        juce::StringArray names;
        std::vector<int> indices, unique;   // indice du port dans ShowGraph, -1 : absent
        juce::MidiBuffer silence;
    };

    //==========================================================================
    /** Sorties MIDI choisies. Broche normale : envoyée à tous les ports choisis (ou au seul choisi) ;
        à partir de deux ports, une broche en plus par port. */
    class HardwareMidiOutputNode : public nodes::BasicNode,
                                   public MultiMidiInput
    {
    public:
        HardwareMidiOutputNode (ShowGraph& g, const juce::String& name, juce::StringArray portNames, std::vector<int> portIndices)
            : BasicNode (name, 0, 0, true, false), graph (g), names (std::move (portNames)), indices (std::move (portIndices))
        {
            for (auto index : indices)
                if (index >= 0 && std::find (unique.begin(), unique.end(), index) == unique.end())
                    unique.push_back (index);
        }

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            buffer.clear();

            // ShowGraph envoie chaque port à son appareil après le graphe.
            for (auto index : unique)
                graph.getMidiOutputPort (index).addEvents (midi, 0, -1, 0);

            midi.clear();
        }

        int getNumExtraMidiInputs() const override                  { return names.size() > 1 ? names.size() : 0; }
        juce::String getExtraMidiInputName (int k) const override   { return names[k]; }
        juce::String getMainMidiInputName() const override          { return names.size() == 1 ? names[0] : rc::tr ("Tous"); }

        void receiveExtraMidi (int k, const juce::MidiBuffer& messages) override
        {
            if (juce::isPositiveAndBelow (k, (int) indices.size()) && indices[(size_t) k] >= 0)
                graph.getMidiOutputPort (indices[(size_t) k]).addEvents (messages, 0, -1, 0);
        }

    private:
        ShowGraph& graph;
        juce::StringArray names;
        std::vector<int> indices, unique;
    };
}
