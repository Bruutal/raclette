#include "PluginNode.h"

namespace ls::nodes
{
    namespace
    {
        juce::AudioChannelSet channelSetFor (int numChannels)
        {
            return numChannels <= 2 ? juce::AudioChannelSet::canonicalChannelSet (numChannels)
                                    : juce::AudioChannelSet::discreteChannels (numChannels);
        }
    }

    //==========================================================================
    PluginNode::PluginNode (ShowGraph& g, juce::String id, std::unique_ptr<juce::AudioPluginInstance> instance)
        : AudioProcessor (busesFor (*instance)),
          graph (g), nodeId (std::move (id)), plugin (std::move (instance)), snapshot (nodeId)
    {
        setLatencySamples (plugin->getLatencySamples());

        bypassParam = new SyncedBoolParameter (juce::ParameterID { "bypass", 1 }, "Bypass", false);
        addParameter (bypassParam);

        plugin->addListener (&touchTracker);
    }

    PluginNode::~PluginNode()
    {
        plugin->removeListener (&touchTracker);
    }

    juce::AudioProcessorParameter* PluginNode::getLastTouchedParameter() const
    {
        auto index = touchTracker.lastTouched.load();
        auto& params = plugin->getParameters();
        return juce::isPositiveAndBelow (index, params.size()) ? params[index] : nullptr;
    }

    juce::AudioProcessor::BusesProperties PluginNode::busesFor (const juce::AudioPluginInstance& p)
    {
        // Mêmes nombres de canaux que le plugin : le tampon du graphe lui est passé tel quel.
        BusesProperties buses;
        auto ins = p.getTotalNumInputChannels(), outs = p.getTotalNumOutputChannels();

        if (ins > 0)   buses = buses.withInput  ("In",  channelSetFor (ins),  true);
        if (outs > 0)  buses = buses.withOutput ("Out", channelSetFor (outs), true);

        return buses;
    }

    void PluginNode::prepareToPlay (double sampleRate, int blockSize)
    {
        plugin->setRateAndBufferSizeDetails (sampleRate, blockSize);
        plugin->prepareToPlay (sampleRate, blockSize);
        setLatencySamples (plugin->getLatencySamples());
    }

    //==========================================================================
    bool PluginNode::computeActive()
    {
        auto& ctx = graph.getBlockContext();
        auto* show = ctx.show;

        if (show == nullptr)
            return true;

        if (show != cachedShow)
        {
            cachedShow = show;
            cachedActivityIndex = -1;

            for (size_t i = 0; i < show->pluginActivity.size(); ++i)
                if (show->pluginActivity[i].nodeId == nodeId)
                    cachedActivityIndex = (int) i;
        }

        if (cachedActivityIndex < 0)
            return true;   // toujours actif

        auto& flags = show->pluginActivity[(size_t) cachedActivityIndex].activeBySong;
        auto isOnIn = [&flags] (int songIndex)
        {
            return juce::isPositiveAndBelow (songIndex, (int) flags.size()) && flags[(size_t) songIndex] != 0;
        };

        // En lecture : actif si l'une des chansons de ce bloc l'utilise (enchaînement).
        if (ctx.numSegments > 0)
        {
            for (int s = 0; s < ctx.numSegments; ++s)
                if (isOnIn (ctx.songIndexOfEntry (ctx.segments[s].entry)))
                    return true;

            return false;
        }

        // À l'arrêt : d'après la chanson courante, pour qu'il soit prêt au démarrage.
        return isOnIn (ctx.songIndexOfEntry (ctx.currentEntry));
    }

    void PluginNode::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        // Snapshot : même éteint, le plugin reçoit ses valeurs (prêt quand il se rallume).
        // Indices : d'abord les paramètres de l'enveloppe (bypass), puis ceux du plugin.
        snapshot.apply (graph.getBlockContext(), [this] (int i) -> juce::AudioProcessorParameter*
        {
            auto& own = getParameters();
            if (i < own.size())
                return own[i];

            auto& pluginParams = plugin->getParameters();
            return juce::isPositiveAndBelow (i - own.size(), pluginParams.size()) ? pluginParams[i - own.size()] : nullptr;
        });

        if (graph.getBlockContext().panic)
        {
            // Panique : notes coupées et tampons internes vidés (queues de reverb, delay…)
            playback::BlockContext::addPanicMessages (midi, 0);
            plugin->reset();
        }

        auto active = computeActive();
        activeNow = active;

        if (active != wasActive)
        {
            // Transition : on relâche toutes les notes, côté plugin.
            for (int channel = 1; channel <= 16; ++channel)
                midi.addEvent (juce::MidiMessage::allNotesOff (channel), 0);

            wasActive = active;

            if (! active)
            {
                // Un dernier bloc traité, pour que le plugin reçoive le « all notes off ».
                plugin->processBlock (buffer, midi);
                return;
            }
        }

        if (! active)
        {
            // Éteint : le plugin n'est pas appelé. Les canaux d'entrée passent tels quels
            // (un effet devient transparent) ; au-delà, silence (un synthé se tait).
            for (int channel = getTotalNumInputChannels(); channel < buffer.getNumChannels(); ++channel)
                buffer.clear (channel, 0, buffer.getNumSamples());

            midi.clear();
            return;
        }

        if (bypassParam->get())
            plugin->processBlockBypassed (buffer, midi);   // bypass du plugin : queues conservées
        else
            plugin->processBlock (buffer, midi);
    }
}
