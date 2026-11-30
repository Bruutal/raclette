#pragma once

#include "OutputMeter.h"
#include "SequencerModules.h"
#include <type_traits>

namespace ls::metering
{
    /** Une node du graphe, mesurée en sortie : Metered<TrackNode>, Metered<PluginNode>…
        Elle reste un T (dynamic_cast vers T inchangé) ; ShowEngine la retrouve comme OutputMeter. */
    template <typename T>
    class Metered : public T,
                    public OutputMeter
    {
    public:
        using T::T;
        using T::processBlock;

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            T::processBlock (buffer, midi);

            OutputMeter::measureAudio (buffer, this->getTotalNumOutputChannels());

            if (this->producesMidi())
                OutputMeter::measureMidi (midi);

            if constexpr (std::is_base_of_v<modules::MultiMidiOutput, T>)
                for (int k = 0; k < juce::jmin (this->getNumExtraMidiOutputs(), (int) OutputMeter::maxExtraMidi); ++k)
                    if (! this->getExtraMidiOutput (k).isEmpty())
                        OutputMeter::markExtraMidi (k);
        }
    };

    template <typename T, typename... Args>
    std::unique_ptr<T> makeMetered (Args&&... args)
    {
        return std::make_unique<Metered<T>> (std::forward<Args> (args)...);
    }
}
