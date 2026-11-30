#include "Nodes.h"

namespace rc::nodes
{
    SyncedFloatParameter* makeVolumeParameter (const juce::String& id, const juce::String& name)
    {
        juce::NormalisableRange<float> range (-60.0f, 12.0f, 0.1f);
        range.setSkewForCentre (-12.0f);

        return new SyncedFloatParameter (juce::ParameterID { id, 1 }, name, range, 0.0f,
                                         juce::AudioParameterFloatAttributes().withLabel ("dB"));
    }

    //==========================================================================
    BasicNode::BasicNode (const juce::String& name, int numInputs, int numOutputs, bool midiIn, bool midiOut)
        : AudioProcessor (makeBuses (numInputs, numOutputs)),
          nodeName (name), acceptsMidiFlag (midiIn), producesMidiFlag (midiOut)
    {
    }

    juce::AudioProcessor::BusesProperties BasicNode::makeBuses (int numInputs, int numOutputs)
    {
        BusesProperties buses;

        if (numInputs > 0)
            buses = buses.withInput ("In", juce::AudioChannelSet::canonicalChannelSet (numInputs), true);

        if (numOutputs > 0)
            buses = buses.withOutput ("Out", juce::AudioChannelSet::canonicalChannelSet (numOutputs), true);

        return buses;
    }

    //==========================================================================
    TrackNode::TrackNode (ShowGraph& g, const juce::String& nodeId, juce::String id)
        : BasicNode ("Piste", 2, 2, false, false), graph (g), trackId (std::move (id)), snapshot (nodeId)
    {
        // AudioProcessor::addParameter prend possession des paramètres.
        volumeParam = makeVolumeParameter ("volume", "Volume");
        muteParam   = new SyncedBoolParameter (juce::ParameterID { "mute", 1 }, "Mute", false);
        addParameter (volumeParam);
        addParameter (muteParam);
    }

    void TrackNode::prepareToPlay (double sampleRate, int blockSize)
    {
        volume.reset (sampleRate, 0.02);   // 20 ms de lissage : pas de clic sur les changements de volume
        input.setSize (2, juce::jmax (blockSize, 512));
    }

    void TrackNode::setTake (recording::TakeWriter* newTake)
    {
        const juce::SpinLock::ScopedLockType lock (takeLock);
        take = newTake;
    }

    int TrackNode::findTrackIndex (const playback::CompiledShow& show)
    {
        if (&show != cachedShow)
        {
            cachedShow = &show;
            cachedIndex = -1;

            for (size_t i = 0; i < show.tracks.size(); ++i)
                if (show.tracks[i].id == trackId)
                    cachedIndex = (int) i;
        }

        return cachedIndex;
    }

    void TrackNode::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        // L'entrée (broches d'entrée de la node) d'abord : le tampon sert ensuite à la sortie.
        auto n = buffer.getNumSamples();
        if (input.getNumSamples() < n)
            input.setSize (2, n, false, false, true);

        for (int ch = 0; ch < 2; ++ch)
            input.copyFrom (ch, 0, buffer, juce::jmin (ch, buffer.getNumChannels() - 1), 0, n);

        buffer.clear();
        midi.clear();

        auto& ctx = graph.getBlockContext();
        snapshot.apply (ctx, [this] (int i) { return juce::isPositiveAndBelow (i, getParameters().size()) ? getParameters()[i] : nullptr; });

        if (ctx.show == nullptr)
            return;

        auto index = findTrackIndex (*ctx.show);
        if (index < 0)
            return;

        // Volume et mute : paramètres de la node (MIDI learn, snapshots). Solo : compilé.
        auto& track = ctx.show->tracks[(size_t) index];
        auto audible = ! muteParam->get() && track.soloAudible;
        volume.setTargetValue (audible ? juce::Decibels::decibelsToGain (volumeParam->get(), -60.0f) : 0.0f);

        auto sr = ctx.sampleRate;

        // Enregistrement : l'entrée, pendant la lecture, segment par segment
        {
            const juce::SpinLock::ScopedTryLockType lock (takeLock);

            if (lock.isLocked() && take != nullptr && track.armed)
                for (int s = 0; s < ctx.numSegments; ++s)
                {
                    auto& seg = ctx.segments[s];
                    if (take->position.advance (seg.entry, seg.startSeconds, seg.numSamples, sr))
                        take->write (input, seg.startSample, seg.numSamples);
                }
        }

        for (int s = 0; s < ctx.numSegments; ++s)
        {
            auto& seg = ctx.segments[s];
            auto* song = ctx.songOf (seg);

            if (song == nullptr || ! juce::isPositiveAndBelow (index, (int) song->eventsByTrack.size()))
                continue;

            auto segStart = seg.startSeconds;
            auto segEnd   = segStart + seg.numSamples / sr;
            auto segLast  = seg.startSample + seg.numSamples;

            for (auto& event : song->eventsByTrack[(size_t) index])
            {
                auto s0 = juce::jmax (segStart, event.start);
                auto s1 = juce::jmin (segEnd, event.start + event.length);

                if (s1 <= s0 || event.stream == nullptr)
                    continue;

                auto outStart = seg.startSample + (int) std::llround ((s0 - segStart) * sr);
                auto outEnd   = juce::jmin (segLast, seg.startSample + (int) std::llround ((s1 - segStart) * sr));

                if (outEnd <= outStart)
                    continue;

                event.stream->render (buffer, outStart, outEnd - outStart, s0 - event.start, sr,
                                      [&event] (double t) { return event.gainAt (t); });
            }
        }

        // Écoute de l'entrée : elle passe par le volume et le mute de la piste
        if (track.monitor)
            for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
                buffer.addFrom (ch, 0, input, ch, 0, n);

        volume.applyGain (buffer, buffer.getNumSamples());
    }

    //==========================================================================
    MidiTrackNode::MidiTrackNode (ShowGraph& g, const juce::String& nodeId, juce::String id)
        : BasicNode ("Piste MIDI", 0, 0, true, true), graph (g), trackId (std::move (id)), snapshot (nodeId)
    {
        muteParam = new SyncedBoolParameter (juce::ParameterID { "mute", 1 }, "Mute", false);
        addParameter (muteParam);
    }

    int MidiTrackNode::findTrackIndex (const playback::CompiledShow& show)
    {
        if (&show != cachedShow)
        {
            cachedShow = &show;
            cachedIndex = -1;

            for (size_t i = 0; i < show.tracks.size(); ++i)
                if (show.tracks[i].id == trackId)
                    cachedIndex = (int) i;
        }

        return cachedIndex;
    }

    void MidiTrackNode::setTake (recording::MidiTake* newTake)
    {
        const juce::SpinLock::ScopedLockType lock (takeLock);
        take = newTake;
    }

    void MidiTrackNode::sendPreview (const juce::MidiMessage& message)
    {
        if (message.getRawDataSize() > 3)
            return;

        previewFifo.write (1).forEach ([this, &message] (int index)
        {
            auto& m = previewMessages[index];
            m.size = message.getRawDataSize();
            std::memcpy (m.bytes, message.getRawData(), (size_t) m.size);
        });
    }

    void MidiTrackNode::emit (juce::MidiBuffer& midi, const playback::CompiledMidiEvent& event, int offset)
    {
        auto status = event.bytes[0] & 0xf0;
        auto size = status == 0xc0 ? 2 : 3;
        midi.addEvent (event.bytes, size, offset);

        if (status == 0x90 && event.bytes[2] > 0)
            activeNotes[event.bytes[1] & 0x7f] = (juce::uint8) juce::jmin (255, activeNotes[event.bytes[1] & 0x7f] + 1);
        else if (status == 0x80 || status == 0x90)
            activeNotes[event.bytes[1] & 0x7f] = (juce::uint8) juce::jmax (0, activeNotes[event.bytes[1] & 0x7f] - 1);
        else if (status == 0xb0 && event.bytes[1] == 64)
            sustainOn = event.bytes[2] >= 64;
    }

    void MidiTrackNode::releaseAll (juce::MidiBuffer& midi, int offset)
    {
        for (int note = 0; note < 128; ++note)
        {
            if (activeNotes[note] > 0)
                midi.addEvent (juce::MidiMessage::noteOff (channel, note), offset);
            activeNotes[note] = 0;
        }

        if (sustainOn)
            midi.addEvent (juce::MidiMessage::controllerEvent (channel, 64, 0), offset);

        sustainOn = false;
    }

    void MidiTrackNode::chase (juce::MidiBuffer& midi, const playback::CompiledMidiTrack& track,
                               double beforeSeconds, int offset)
    {
        int lastValue[128];
        std::fill (std::begin (lastValue), std::end (lastValue), -1);
        int lastProgram = -1;

        for (auto& event : track.events)
        {
            if (event.seconds >= beforeSeconds - 1.0e-9)
                break;

            auto status = event.bytes[0] & 0xf0;
            if (status == 0xc0)        lastProgram = event.bytes[1];
            else if (status == 0xb0)   lastValue[event.bytes[1] & 0x7f] = event.bytes[2];
        }

        if (lastProgram >= 0)
            midi.addEvent (juce::MidiMessage::programChange (channel, lastProgram), offset);

        for (int cc = 0; cc < 128; ++cc)
            if (lastValue[cc] >= 0)
            {
                midi.addEvent (juce::MidiMessage::controllerEvent (channel, cc, lastValue[cc]), offset);
                if (cc == 64)
                    sustainOn = lastValue[cc] >= 64;
            }
    }

    void MidiTrackNode::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        // Ce qui arrive sur l'entrée MIDI de la node (clavier…), mis de côté
        incoming.clear();
        incoming.addEvents (midi, 0, -1, 0);

        buffer.clear();
        midi.clear();

        auto& ctx = graph.getBlockContext();
        snapshot.apply (ctx, [this] (int i) { return juce::isPositiveAndBelow (i, getParameters().size()) ? getParameters()[i] : nullptr; });

        auto trackIndex = ctx.show != nullptr ? findTrackIndex (*ctx.show) : -1;
        auto armed = trackIndex >= 0 && ctx.show->tracks[(size_t) trackIndex].armed;

        // Thru : la piste armée joue ce qu'on lui envoie, sur son canal. Désarmée, elle laisse
        // encore passer les relâchements (note-off, sustain relâché) : pas de note bloquée.
        if (trackIndex >= 0)
        {
            auto outChannel = ctx.show->tracks[(size_t) trackIndex].midiChannel;

            for (const auto metadata : incoming)
            {
                auto message = metadata.getMessage();
                auto release = message.isNoteOff() || (message.isController() && message.getControllerNumber() == 64
                                                                               && message.getControllerValue() < 64);
                if (! armed && ! release)
                    continue;

                if (message.getChannel() > 0)
                    message.setChannel (outChannel);
                midi.addEvent (message, metadata.samplePosition);
            }
        }

        if (armed && ! incoming.isEmpty())
        {
            // Enregistrement, pendant la lecture
            const juce::SpinLock::ScopedTryLockType lock (takeLock);

            if (lock.isLocked() && take != nullptr)
                for (int s = 0; s < ctx.numSegments; ++s)
                {
                    auto& seg = ctx.segments[s];
                    if (! take->position.advance (seg.entry, seg.startSeconds, seg.numSamples, ctx.sampleRate))
                        continue;

                    for (const auto metadata : incoming)
                        if (metadata.samplePosition >= seg.startSample && metadata.samplePosition < seg.startSample + seg.numSamples)
                            take->add (seg.startSeconds + (metadata.samplePosition - seg.startSample) / ctx.sampleRate,
                                       metadata.getMessage());
                }
        }
        else if (armed)
        {
            // Rien reçu : la prise avance quand même (sa fin, ses sauts)
            const juce::SpinLock::ScopedTryLockType lock (takeLock);

            if (lock.isLocked() && take != nullptr)
                for (int s = 0; s < ctx.numSegments; ++s)
                    take->position.advance (ctx.segments[s].entry, ctx.segments[s].startSeconds,
                                            ctx.segments[s].numSamples, ctx.sampleRate);
        }

        // Aperçu (éditeur MIDI) : joué tout de suite, transport arrêté ou non.
        previewFifo.read (previewFifo.getNumReady()).forEach ([this, &midi] (int i)
        {
            midi.addEvent (previewMessages[i].bytes, previewMessages[i].size, 0);
        });

        if (ctx.panic)
        {
            releaseAll (midi, 0);
            playback::BlockContext::addPanicMessages (midi, 0);
        }

        auto index = ctx.show != nullptr ? findTrackIndex (*ctx.show) : -1;
        auto stopPlayback = [&]
        {
            if (playing)
                releaseAll (midi, 0);
            playing = false;
        };

        if (index < 0 || ctx.numSegments == 0)
        {
            stopPlayback();
            return;
        }

        auto& track = ctx.show->tracks[(size_t) index];
        auto audible = ! muteParam->get() && track.soloAudible;
        auto sr = ctx.sampleRate;

        if (track.midiChannel != channel)
        {
            stopPlayback();
            channel = track.midiChannel;
        }

        for (int s = 0; s < ctx.numSegments; ++s)
        {
            auto& seg = ctx.segments[s];
            auto* song = ctx.songOf (seg);
            auto segStart = seg.startSeconds;
            auto segEnd   = segStart + seg.numSamples / sr;

            const playback::CompiledMidiTrack* data = (song != nullptr && juce::isPositiveAndBelow (index, (int) song->midiByTrack.size()))
                                                        ? &song->midiByTrack[(size_t) index] : nullptr;

            if (data == nullptr || ! audible)
            {
                if (playing)
                    releaseAll (midi, seg.startSample);
                playing = false;
                continue;
            }

            auto continuous = playing && seg.entry == lastEntry && std::abs (segStart - lastEndSeconds) < 2.0 / sr;

            // Contenu modifié pendant la lecture : on relâche, puis on reprend sans saut.
            if (continuous && data->contentHash != lastHash)
                releaseAll (midi, seg.startSample);

            if (! continuous)
            {
                if (playing)
                    releaseAll (midi, seg.startSample);

                chase (midi, *data, segStart, seg.startSample);
            }

            auto& events = data->events;
            playback::CompiledMidiEvent probe;
            probe.seconds = segStart;
            probe.order = 0;

            for (auto it = std::lower_bound (events.begin(), events.end(), probe); it != events.end() && it->seconds < segEnd; ++it)
            {
                auto offset = seg.startSample + (int) std::llround ((it->seconds - segStart) * sr);
                offset = juce::jlimit (seg.startSample, seg.startSample + seg.numSamples - 1, offset);
                emit (midi, *it, offset);
            }

            playing = true;
            lastEntry = seg.entry;
            lastEndSeconds = segEnd;
            lastHash = data->contentHash;
        }
    }

    //==========================================================================
    ClickNode::ClickNode (ShowGraph& g, const juce::String& nodeId)
        : BasicNode ("Clic", 0, 2, false, true), graph (g), snapshot (nodeId)
    {
        enabledParam = new SyncedBoolParameter (juce::ParameterID { "enabled", 1 }, "Clic", false);
        volumeParam  = makeVolumeParameter ("volume", "Volume");
        addParameter (enabledParam);
        addParameter (volumeParam);
    }

    void ClickNode::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        midi.clear();

        auto n  = buffer.getNumSamples();
        auto& ctx = graph.getBlockContext();
        auto sr = ctx.sampleRate;

        snapshot.apply (ctx, [this] (int i) { return juce::isPositiveAndBelow (i, getParameters().size()) ? getParameters()[i] : nullptr; });

        if (ctx.panic)
        {
            for (int i = 0; i < numPending; ++i)
                midi.addEvent (juce::MidiMessage::noteOff (pending[i].channel, pending[i].note), 0);

            numPending = 0;
            voiceSample = nullptr;
        }

        // 1. Note-off des notes précédentes (elles peuvent tomber dans un bloc ultérieur)
        for (int i = 0; i < numPending;)
        {
            if (pending[i].samplesLeft < n)
            {
                midi.addEvent (juce::MidiMessage::noteOff (pending[i].channel, pending[i].note),
                               juce::jmax (0, pending[i].samplesLeft));
                pending[i] = pending[--numPending];
            }
            else
            {
                pending[i].samplesLeft -= n;
                ++i;
            }
        }

        // 2. Temps qui tombent dans ce bloc (un par temps entier, exact avec les rampes)
        int numTriggers = 0;
        const playback::CompiledClick* click = ctx.show != nullptr ? &ctx.show->click : nullptr;

        if (click != nullptr && enabledParam->get())
        {
            for (int s = 0; s < ctx.numSegments; ++s)
            {
                auto& seg = ctx.segments[s];
                auto* song = ctx.songOf (seg);
                if (song == nullptr)
                    continue;

                auto t0 = seg.startSeconds;
                auto t1 = t0 + seg.numSamples / sr;
                auto b0 = musical::secondsToBeat (song->tempo, t0);
                auto b1 = musical::secondsToBeat (song->tempo, t1);

                // Une pulsation par unité du dénominateur (croches en 7/8), accent en début de mesure.
                song->timeline.forEachPulse (b0, b1, [&] (double beat, bool isBarStart)
                {
                    if (numTriggers >= maxTriggers)
                        return;

                    auto tk = musical::beatToSeconds (song->tempo, beat);
                    auto offset = seg.startSample + (int) std::llround ((tk - t0) * sr);
                    offset = juce::jlimit (seg.startSample, seg.startSample + seg.numSamples - 1, offset);
                    triggers[numTriggers++] = { offset, isBarStart };
                });
            }
        }

        // 3. Rendu : déclenchement des sons et des notes, lecture de la voix
        int next = 0;
        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < n; ++i)
        {
            while (next < numTriggers && triggers[next].offset == i)
            {
                auto accent = triggers[next].accent;

                if (click->audioEnabled)
                {
                    voiceSample = accent ? click->accent : click->beat;
                    voicePosition = 0.0;
                }

                if (click->midiEnabled && numPending < maxPending)
                {
                    auto note = accent ? click->accentNote : click->beatNote;
                    midi.addEvent (juce::MidiMessage::noteOn (click->midiChannel, note,
                                                              accent ? click->accentVelocity : click->beatVelocity), i);
                    pending[numPending++] = { click->midiChannel, note, i + (int) (0.05 * sr) };   // note de 50 ms
                }

                ++next;
            }

            if (voiceSample != nullptr)
            {
                auto& data = voiceSample->buffer;
                auto length = data.getNumSamples();
                auto index = (int) voicePosition;

                if (index + 1 >= length)
                {
                    voiceSample = nullptr;
                    continue;
                }

                auto frac = (float) (voicePosition - index);
                auto* src = data.getReadPointer (0);
                auto value = (src[index] + frac * (src[index + 1] - src[index]))
                               * juce::Decibels::decibelsToGain (volumeParam->get(), -60.0f);

                left[i] += value;
                if (right != nullptr)
                    right[i] += value;

                voicePosition += voiceSample->sampleRate / sr;
            }
        }
    }
}
