#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

namespace ls::metering
{
    /** Activité des sorties d'une node, pour animer les câbles du rack.

        Le thread audio dépose la crête de chaque sortie audio et signale les messages MIDI ;
        l'interface les relève (et les remet à zéro) une trentaine de fois par seconde. */
    class OutputMeter
    {
    public:
        static constexpr int maxChannels = 32, maxExtraMidi = 32;

        virtual ~OutputMeter() = default;

        // --- Thread audio -----------------------------------------------------------
        void measureAudio (const juce::AudioBuffer<float>& buffer, int numOutputs) noexcept
        {
            auto n = juce::jmin (numOutputs, buffer.getNumChannels(), maxChannels);

            for (int ch = 0; ch < n; ++ch)
            {
                auto peak = buffer.getMagnitude (ch, 0, buffer.getNumSamples());
                if (peak > peaks[ch].load (std::memory_order_relaxed))
                    peaks[ch].store (peak, std::memory_order_relaxed);
            }
        }

        void measureMidi (const juce::MidiBuffer& midi) noexcept
        {
            if (! midi.isEmpty())
                midiActivity.store (true, std::memory_order_relaxed);
        }

        void markExtraMidi (int index) noexcept
        {
            if (juce::isPositiveAndBelow (index, maxExtraMidi))
                extraMidiActivity.fetch_or (1u << (unsigned) index, std::memory_order_relaxed);
        }

        // --- Thread de l'interface ----------------------------------------------------
        float takePeak (int channel) noexcept
        {
            return juce::isPositiveAndBelow (channel, maxChannels) ? peaks[channel].exchange (0.0f) : 0.0f;
        }

        bool takeMidi() noexcept   { return midiActivity.exchange (false); }

        /** Bits des sorties MIDI en plus actives depuis le dernier relevé. */
        juce::uint32 takeExtraMidi() noexcept   { return extraMidiActivity.exchange (0u); }

    private:
        std::atomic<float> peaks[maxChannels] {};
        std::atomic<bool> midiActivity { false };
        std::atomic<juce::uint32> extraMidiActivity { 0u };
    };
}
