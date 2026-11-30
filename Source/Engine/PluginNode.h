#pragma once

#include "Nodes.h"

// LiveStage — PluginNode.h, révision 2 (TouchTracker)

namespace ls::nodes
{
    /**
        Enveloppe d'un plugin dans le graphe. Le plugin lui-même (AudioPluginInstance)
        est détenu ici ; c'est cette enveloppe qui est la node du graphe.

        À chaque bloc, elle choisit entre trois états :
          - actif  : traitement normal ;
          - bypass : le plugin tourne en mode bypass (le sien, s'il en a un), ce qui
                     conserve par exemple les queues de reverb et de delay ;
          - éteint : le plugin n'est plus appelé du tout, zéro CPU. Un effet laisse
                     passer le signal tel quel, un synthé se tait.

        « Éteint » découle de l'activité par chanson : le plugin s'éteint dans les
        chansons où il ne sert pas et se rallume, instantanément, dans celles où il
        sert (au bloc audio près, y compris en plein enchaînement). Un « all notes
        off » est envoyé à chaque transition pour éviter les notes bloquées.

        C'est aussi l'endroit où viendront se brancher le MIDI learn, les snapshots
        et l'automation des paramètres du plugin.
    */
    class PluginNode : public juce::AudioProcessor
    {
    public:
        PluginNode (ShowGraph&, juce::String nodeId, std::unique_ptr<juce::AudioPluginInstance>);
        ~PluginNode() override;

        juce::AudioPluginInstance& getPlugin() noexcept     { return *plugin; }
        const juce::String& getNodeId() const noexcept      { return nodeId; }

        /** Bypass : un paramètre de l'enveloppe (assignable en MIDI, mémorisable en snapshot). */
        SyncedBoolParameter& getBypass() noexcept            { return *bypassParam; }
        bool isActiveNow() const noexcept                   { return activeNow.load(); }

        /** Dernier paramètre du plugin manipulé dans son interface (pour le MIDI learn). */
        juce::AudioProcessorParameter* getLastTouchedParameter() const;

        // --- AudioProcessor : l'essentiel est délégué au plugin -------------------
        const juce::String getName() const override        { return plugin->getName(); }
        void prepareToPlay (double sampleRate, int blockSize) override;
        void releaseResources() override                    { plugin->releaseResources(); }
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        double getTailLengthSeconds() const override        { return plugin->getTailLengthSeconds(); }
        bool acceptsMidi() const override                   { return plugin->acceptsMidi(); }
        bool producesMidi() const override                  { return plugin->producesMidi(); }
        bool isMidiEffect() const override                  { return plugin->isMidiEffect(); }

        // L'éditeur est celui du plugin, ouvert directement sur lui (voir RackView).
        juce::AudioProcessorEditor* createEditor() override  { return nullptr; }
        bool hasEditor() const override                      { return false; }

        int getNumPrograms() override                        { return plugin->getNumPrograms(); }
        int getCurrentProgram() override                     { return plugin->getCurrentProgram(); }
        void setCurrentProgram (int index) override          { plugin->setCurrentProgram (index); }
        const juce::String getProgramName (int index) override { return plugin->getProgramName (index); }
        void changeProgramName (int index, const juce::String& name) override { plugin->changeProgramName (index, name); }

        void getStateInformation (juce::MemoryBlock& data) override        { plugin->getStateInformation (data); }
        void setStateInformation (const void* data, int size) override     { plugin->setStateInformation (data, size); }

    private:
        static BusesProperties busesFor (const juce::AudioPluginInstance&);
        bool computeActive();

        /** Écoute le plugin pour noter le début d'un geste dans son interface.
            Objet séparé : l'enveloppe n'hérite que d'AudioProcessor (pas d'ambiguïté de noms). */
        struct TouchTracker : public juce::AudioProcessorListener
        {
            std::atomic<int> lastTouched { -1 };

            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails&) override {}
            void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override { lastTouched = index; }
        };

        ShowGraph& graph;
        const juce::String nodeId;
        std::unique_ptr<juce::AudioPluginInstance> plugin;

        SyncedBoolParameter* bypassParam = nullptr;
        std::atomic<bool> activeNow { true };
        TouchTracker touchTracker;
        SnapshotTarget snapshot;
        bool wasActive = true;

        const playback::CompiledShow* cachedShow = nullptr;
        int cachedActivityIndex = -1;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginNode)
    };
}
