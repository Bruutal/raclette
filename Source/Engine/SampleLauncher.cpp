#include "SampleLauncher.h"
#include "../App/Translation.h"

namespace rc::modules
{
    namespace
    {
        juce::String utf8 (const char* text)   { return rc::tr (text); }   // texte visible, traduit
    }

    SampleLauncherModule::SampleLauncherModule (ShowGraph& g, const juce::String& id)
        : ModuleNode (g, id, "Sample launcher", 0, 2, true, false), nodeId (id)
    {
        note              = new juce::AudioParameterInt (juce::ParameterID { "note", 1 }, "Note", 0, 127, 36);
        channel           = new juce::AudioParameterInt (juce::ParameterID { "channel", 1 }, "Canal (0 = tous)", 0, 16, 0);
        volume            = nodes::makeVolumeParameter ("volume", "Volume");
        velocitySensitive = new juce::AudioParameterBool (juce::ParameterID { "velocity", 1 }, utf8 ("Volume selon la vélocité"), true);
        noteOffStops      = new juce::AudioParameterBool (juce::ParameterID { "noteOff", 1 }, utf8 ("Note-off : arrête le son"), false);
        monophonic        = new juce::AudioParameterBool (juce::ParameterID { "mono", 1 }, utf8 ("Une seule voix (coupe la précédente)"), false);

        for (auto* p : std::initializer_list<juce::AudioProcessorParameter*> {
                 note, channel, volume, velocitySensitive, noteOffStops, monophonic })
            addParameter (p);
    }

    void SampleLauncherModule::prepareToPlay (double sampleRate, int)
    {
        currentRate = sampleRate > 0.0 ? sampleRate : 48000.0;
        fadeSamples = juce::jmax (1, (int) (currentRate * 0.005));   // 5 ms : arrêt sans clic
        fadeInSamples = juce::jmax (1, (int) (currentRate * 0.001));   // 1 ms : l'attaque reste nette
        masterGain.reset (currentRate, 0.02);
        masterGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->get(), -60.0f));
    }

    void SampleLauncherModule::setSamples (std::vector<Layer> newLayers)
    {
        {
            const juce::SpinLock::ScopedLockType lock (layersLock);
            std::swap (layers, newLayers);
            numVoices = 0;   // les voix pointaient vers les anciens samples
        }
        // newLayers (les anciens) sont libérés ici, sur le thread de l'interface.
    }

    void SampleLauncherModule::trigger (int velocity)
    {
        ++hits;
        lastVelocity = velocity;

        if (monophonic->get())
            releaseAll (false);

        auto velocityGain = velocitySensitive->get() ? (float) velocity / 127.0f : 1.0f;

        for (auto& layer : layers)
        {
            if (velocity < layer.velocityLow || velocity > layer.velocityHigh
                 || layer.audio == nullptr || layer.audio->buffer.getNumSamples() == 0)
                continue;

            auto startPosition = -layer.offsetSeconds * layer.audio->sampleRate;
            if (startPosition >= (double) layer.audio->buffer.getNumSamples())
                continue;   // tout le son est avant le coup

            // Voix libre, sinon la plus ancienne
            auto index = numVoices;

            if (numVoices < maxVoices)
            {
                ++numVoices;
            }
            else
            {
                index = 0;
                for (int v = 1; v < maxVoices; ++v)
                    if (voices[v].age < voices[index].age)
                        index = v;
            }

            auto& voice = voices[index];
            voice.layer = &layer;
            voice.position = startPosition;
            voice.envelopeIndex = 0;
            voice.fadeInLeft = startPosition > 0.0 ? fadeInSamples : 0;
            voice.step = layer.audio->sampleRate / currentRate;
            voice.gain = layer.gain * velocityGain;
            voice.fadeLeft = -1;
            voice.age = ++voiceCounter;
        }
    }

    void SampleLauncherModule::releaseAll (bool immediately)
    {
        if (immediately)
        {
            numVoices = 0;
            return;
        }

        for (int v = 0; v < numVoices; ++v)
            if (voices[v].fadeLeft < 0)
                voices[v].fadeLeft = fadeSamples;
    }

    void SampleLauncherModule::render (juce::AudioBuffer<float>& buffer, int start, int count)
    {
        if (count <= 0 || buffer.getNumChannels() == 0)
            return;

        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

        for (int v = 0; v < numVoices;)
        {
            auto& voice = voices[v];
            auto& source = voice.layer->audio->buffer;
            auto length = source.getNumSamples();
            auto* src0 = source.getReadPointer (0);
            auto* src1 = source.getNumChannels() > 1 ? source.getReadPointer (1) : src0;
            auto finished = false;

            auto& envelope = voice.layer->envelope;
            auto envelopeSize = (int) envelope.size();

            for (int i = 0; i < count; ++i)
            {
                if (voice.position < 0.0)   // son décalé vers la droite : pas encore commencé
                {
                    if (voice.fadeLeft >= 0)    // arrêté avant d'avoir commencé
                    {
                        finished = true;
                        break;
                    }

                    voice.position += voice.step;
                    continue;
                }

                auto index = (int) voice.position;

                if (index >= length)
                {
                    finished = true;
                    break;
                }

                // Interpolation linéaire (fichier à une autre fréquence que l'interface)
                auto frac = (float) (voice.position - (double) index);
                auto next = index + 1 < length ? index + 1 : index;
                auto l = src0[index] + frac * (src0[next] - src0[index]);
                auto r = src1[index] + frac * (src1[next] - src1[index]);

                auto gain = voice.gain;

                if (envelopeSize > 0)
                {
                    while (voice.envelopeIndex < envelopeSize && envelope[(size_t) voice.envelopeIndex].position <= voice.position)
                        ++voice.envelopeIndex;

                    auto k = voice.envelopeIndex;

                    if (k == envelopeSize)
                    {
                        auto last = envelope.back().gain;

                        if (last <= 0.0f)   // silence jusqu'au bout : la voix est libérée
                        {
                            finished = true;
                            break;
                        }

                        gain *= last;
                    }
                    else if (k == 0)
                    {
                        gain *= envelope.front().gain;
                    }
                    else
                    {
                        auto& a = envelope[(size_t) k - 1];
                        auto& b = envelope[(size_t) k];
                        gain *= a.gain + (b.gain - a.gain) * (float) ((voice.position - a.position) / (b.position - a.position));
                    }
                }

                if (voice.fadeInLeft > 0)
                    gain *= 1.0f - (float) voice.fadeInLeft-- / (float) fadeInSamples;

                if (voice.fadeLeft >= 0)
                {
                    gain *= (float) voice.fadeLeft / (float) fadeSamples;

                    if (voice.fadeLeft-- == 0)
                    {
                        finished = true;
                        break;
                    }
                }

                left[start + i] += l * gain;
                if (right != nullptr)
                    right[start + i] += r * gain;

                voice.position += voice.step;
            }

            if (finished)
                voices[v] = voices[--numVoices];
            else
                ++v;
        }
    }

    void SampleLauncherModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        applySnapshot();   // snapshots et automation

        auto n = buffer.getNumSamples();
        masterGain.setTargetValue (juce::Decibels::decibelsToGain (volume->get(), -60.0f));

        const juce::SpinLock::ScopedTryLockType lock (layersLock);

        if (! lock.isLocked())   // samples en cours de remplacement : un bloc de silence
        {
            masterGain.skip (n);
            midi.clear();
            return;
        }

        if (auto velocity = pendingPreview.exchange (0); velocity > 0)
            trigger (velocity);

        auto wantedNote = note->get();
        auto wantedChannel = channel->get();
        auto position = 0;

        for (const auto metadata : midi)
        {
            auto at = juce::jlimit (0, n, metadata.samplePosition);
            if (at > position)
            {
                render (buffer, position, at - position);
                position = at;
            }

            auto m = metadata.getMessage();

            if (m.isAllNotesOff() || m.isAllSoundOff())   // panique
            {
                releaseAll (false);
                continue;
            }

            if (learning.load() && m.isNoteOn())
                learnedNote = m.getNoteNumber();   // « Apprendre » : la note, quel que soit le canal

            if (wantedChannel != 0 && m.getChannel() != wantedChannel)
                continue;

            if (m.isNoteOn() && m.getNoteNumber() == wantedNote)
                trigger (m.getVelocity());
            else if (m.isNoteOff() && m.getNoteNumber() == wantedNote && noteOffStops->get())
                releaseAll (false);
        }

        render (buffer, position, n - position);
        midi.clear();

        masterGain.applyGain (buffer, n);
    }
}
