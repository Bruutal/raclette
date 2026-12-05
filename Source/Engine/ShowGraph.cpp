#include "ShowGraph.h"
#include "../Model/Show.h"

namespace
{
    const std::vector<rc::transport::EntryTiming> noEntries;
}

ShowGraph::ShowGraph()
{
    for (int i = 0; i < Console::maxChannels; ++i)
    {
        console.inputGain[i] = 1.0f;
        console.outputGain[i] = 1.0f;
        console.inputPeak[i] = 0.0f;
        console.outputPeak[i] = 0.0f;
        console.liveInputPeak[i] = 0.0f;
        console.liveOutputPeak[i] = 0.0f;
        console.appliedIn[i] = 1.0f;
        console.appliedOut[i] = 1.0f;
    }

    for (int i = 0; i < Console::maxMapped; ++i)
    {
        console.inputMap[i] = i < Console::maxChannels ? i : -1;
        console.outputMap[i] = i < Console::maxChannels ? i : -1;
    }

    // Ports MIDI : tampons alloués une fois pour toutes (rien n'est alloué sur le thread audio)
    for (auto& c : collectors)   c.reset (48000.0);
    for (auto& b : portInputs)   b.ensureSize (2048);
    for (auto& b : portOutputs)  b.ensureSize (2048);
    allMidiInputs.ensureSize (4096);
}

void ShowGraph::prepareToPlay (double sampleRate, int blockSize)
{
    juce::AudioProcessorGraph::prepareToPlay (sampleRate, blockSize);

    for (auto& c : collectors)
        c.reset (sampleRate > 0.0 ? sampleRate : 48000.0);
}

//==============================================================================
// Ports MIDI de l'interface
//==============================================================================
void ShowGraph::setMidiInputPorts (const juce::StringArray& names, const juce::Array<bool>& active)
{
    inputPortNames = names;
    inputPortActive = active;

    const juce::SpinLock::ScopedLockType sl (inputPortLock);

    for (int k = 0; k < maxMidiPorts; ++k)
        inputPortDevices[(size_t) k] = k < names.size() && active[k] ? names[k] : juce::String();

    numInputPorts = juce::jmin (names.size(), (int) maxMidiPorts);
}

void ShowGraph::setMidiOutputPorts (const juce::StringArray& names, const std::vector<juce::MidiOutput*>& outputs)
{
    outputPortNames = names;
    outputPortActive.clearQuick();

    for (int k = 0; k < names.size(); ++k)
        outputPortActive.add (k < (int) outputs.size() && outputs[(size_t) k] != nullptr);

    const juce::SpinLock::ScopedLockType sl (outputPortLock);

    for (int k = 0; k < maxMidiPorts; ++k)
        outputDevices[(size_t) k] = k < (int) outputs.size() ? outputs[(size_t) k] : nullptr;

    numOutputPorts = juce::jmin (names.size(), (int) maxMidiPorts);
}

void ShowGraph::clearMidiOutputs()
{
    const juce::SpinLock::ScopedLockType sl (outputPortLock);   // attend la fin d'un envoi en cours
    outputDevices.fill (nullptr);
}

void ShowGraph::handleMidiPortMessage (const juce::String& deviceName, const juce::MidiMessage& message)
{
    const juce::SpinLock::ScopedLockType sl (inputPortLock);

    for (int k = 0; k < maxMidiPorts; ++k)
        if (inputPortDevices[(size_t) k].isNotEmpty() && inputPortDevices[(size_t) k] == deviceName)
            collectors[(size_t) k].addMessageToQueue (message);
}

namespace
{
    /** Gain (en rampe depuis la valeur du bloc précédent) et crête d'un canal du tampon. */
    void applyConsole (juce::AudioBuffer<float>& buffer, int channel, int numSamples,
                       std::atomic<float>& target, float& applied,
                       std::atomic<float>& peak, std::atomic<float>& livePeak)
    {
        auto gain = target.load();
        buffer.applyGainRamp (channel, 0, numSamples, applied, gain);
        applied = gain;

        auto level = buffer.getMagnitude (channel, 0, numSamples);
        if (level > peak.load())
            peak = level;

        if (level > livePeak.load())
            livePeak = level;
    }
}

void ShowGraph::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto numSamples = buffer.getNumSamples();

    // Console : entrées de l'interface, avant le graphe
    for (int ch = 0; ch < juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels(), (int) Console::maxMapped); ++ch)
        if (auto p = console.inputMap[ch].load(); juce::isPositiveAndBelow (p, (int) Console::maxChannels))
            applyConsole (buffer, ch, numSamples, console.inputGain[p], console.appliedIn[p], console.inputPeak[p], console.liveInputPeak[p]);

    inputMeter.measureAudio (buffer, getTotalNumInputChannels());

    // Entrées MIDI : toutes réunies (reçues par le lecteur), et chaque port à part
    allMidiInputs.clear();
    allMidiInputs.addEvents (midi, 0, numSamples, 0);

    for (int k = 0; k < maxMidiPorts; ++k)
    {
        auto& port = portInputs[(size_t) k];
        port.clear();

        if (k < numInputPorts.load())
            collectors[(size_t) k].removeNextBlockOfMessages (port, numSamples);
    }

    processGraph (buffer, midi);
    midi.clear();   // le graphe n'a plus de sortie MIDI « globale » : tout passe par les ports

    // Sorties MIDI : chaque port vers son appareil ; la panique coupe aussi tous les appareils.
    {
        const juce::SpinLock::ScopedTryLockType sl (outputPortLock);

        for (int k = 0; k < maxMidiPorts; ++k)
        {
            auto& port = portOutputs[(size_t) k];

            if (sl.isLocked() && k < numOutputPorts.load())
                if (auto* device = outputDevices[(size_t) k])
                {
                    if (context.panic)
                        rc::playback::BlockContext::addPanicMessages (port, 0);

                    if (! port.isEmpty())
                        device->sendBlockOfMessagesNow (port);
                }

            port.clear();
        }
    }

    // Console : sorties de l'interface, après le graphe
    for (int ch = 0; ch < juce::jmin (getTotalNumOutputChannels(), buffer.getNumChannels(), (int) Console::maxMapped); ++ch)
        if (auto p = console.outputMap[ch].load(); juce::isPositiveAndBelow (p, (int) Console::maxChannels))
            applyConsole (buffer, ch, numSamples, console.outputGain[p], console.appliedOut[p], console.outputPeak[p], console.liveOutputPeak[p]);
}

void ShowGraph::processGraph (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock);

        context.show = compiled;
        context.sampleRate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
        context.recallSnapshot = -1;

        auto requests = panicRequests.load();
        context.panic = requests != panicSeen;
        panicSeen = requests;

        // Après un saut : le snapshot en vigueur à la nouvelle position.
        if (locatePending)
        {
            locatePending = false;
            context.recallSnapshot = snapshotInEffectAt (transportState.entry, transportState.seconds);
        }

        const auto& timings = compiled != nullptr ? compiled->entryTimings : noEntries;

        context.numSegments = rc::transport::advance (transportState, timings, buffer.getNumSamples(),
                                                      context.sampleRate, context.segments,
                                                      rc::playback::BlockContext::maxSegments);
        context.currentEntry = transportState.entry;
        positionSeconds = transportState.seconds;

        // En lecture : le dernier point de rappel franchi pendant ce bloc (début de partie…).
        for (int s = 0; s < context.numSegments; ++s)
        {
            auto& seg = context.segments[s];

            if (auto* song = context.songOf (seg))
            {
                auto start = seg.startSeconds, end = start + seg.numSamples / context.sampleRate;

                for (auto& r : song->recalls)
                    if (r.seconds >= start - 1.0e-9 && r.seconds < end)
                        context.recallSnapshot = r.snapshot;
            }
        }
    }

    // Demande explicite (clic dans l'interface, Program Change) : prioritaire.
    if (auto requested = snapshotRequest.exchange (-1); requested >= 0)
        context.recallSnapshot = requested;

    if (context.recallSnapshot >= 0 && context.show != nullptr && context.recallSnapshot < context.show->numSnapshots)
        currentSnapshot = context.recallSnapshot;
    else
        context.recallSnapshot = -1;

    applyLfos (buffer.getNumSamples());
    juce::AudioProcessorGraph::processBlock (buffer, midi);
}

void ShowGraph::setLfos (std::vector<Lfo>&& newLfos)
{
    {
        const juce::SpinLock::ScopedLockType lock (lfoLock);
        std::swap (lfos, newLfos);
    }
    // newLfos (l'ancienne table) est libérée ici, sur le thread de l'interface.
}

void ShowGraph::applyLfos (int numSamples)
{
    const juce::SpinLock::ScopedTryLockType lock (lfoLock);
    if (! lock.isLocked())
        return;   // table en cours de remplacement : un bloc sans LFO

    auto blockSeconds = numSamples / context.sampleRate;

    // Position et tempo : ceux de la chanson en cours (début du bloc)
    const rc::playback::CompiledSong* song = nullptr;
    double beat = 0.0, tempo = 120.0;
    bool playing = context.numSegments > 0;

    if (playing)
    {
        song = context.songOf (context.segments[0]);
        if (song != nullptr)
            beat = rc::musical::secondsToBeat (song->tempo, context.segments[0].startSeconds);
    }
    else if (auto index = context.songIndexOfEntry (context.currentEntry); index >= 0)
    {
        song = &context.show->songs[(size_t) index];
        beat = rc::musical::secondsToBeat (song->tempo, positionSeconds);
    }

    if (song != nullptr)
        tempo = rc::musical::tempoAt (song->tempo, beat);

    for (size_t i = 0; i < lfos.size() && i < (size_t) maxLfos; ++i)
    {
        auto& lfo = lfos[i];
        auto& phase = lfoPhase[i];

        if (lfo.synced)
        {
            auto cycle = juce::jmax (1.0e-3, lfo.cycleBeats);

            if (playing && song != nullptr)
                phase = beat / cycle;                                 // calé sur la chanson
            else
                phase += (tempo / 60.0) * blockSeconds / cycle;      // à l'arrêt : libre, au tempo
        }
        else
        {
            phase += lfo.hz * blockSeconds;
        }

        phase -= std::floor (phase);

        auto wave = rc::Lfo::waveAt ((rc::Lfo::Shape) lfo.shape, phase + lfo.phaseOffset);
        auto value = juce::jlimit (0.0f, 1.0f, lfo.offset + lfo.amplitude * (wave + 1.0f) * 0.5f);
        lfoValues[i] = value;

        for (auto& target : lfo.targets)
        {
            auto v = target.min + (target.max - target.min) * value;

            if (target.parameter != nullptr && std::abs (target.parameter->getValue() - v) > 1.0e-5f)
                target.parameter->setValueNotifyingHost (v);
        }
    }
}

int ShowGraph::snapshotInEffectAt (int entry, double seconds) const
{
    if (compiled == nullptr || ! juce::isPositiveAndBelow (entry, (int) compiled->entrySongs.size()))
        return -1;

    auto songIndex = compiled->entrySongs[(size_t) entry];
    if (! juce::isPositiveAndBelow (songIndex, (int) compiled->songs.size()))
        return -1;

    int result = -1;
    for (auto& r : compiled->songs[(size_t) songIndex].recalls)
        if (r.seconds <= seconds + 1.0e-9)
            result = r.snapshot;

    return result;
}

void ShowGraph::setCompiledShow (const rc::playback::CompiledShow* show)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    compiled = show;
}

rc::transport::State ShowGraph::getTransportState() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return transportState;
}

void ShowGraph::play()
{
    const juce::SpinLock::ScopedLockType sl (lock);

    if (compiled == nullptr || compiled->entryTimings.empty())
        return;

    auto entry = juce::jlimit (0, (int) compiled->entryTimings.size() - 1, transportState.entry);

    // Relancer depuis la fin d'une chanson repart de son début.
    if (transportState.seconds >= compiled->entryTimings[(size_t) entry].lengthSeconds - 1.0e-6)
        transportState.seconds = 0.0;

    transportState.entry = entry;
    transportState.playing = true;
}

void ShowGraph::stop()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    transportState.playing = false;
    transportState.clearPending();
}

void ShowGraph::requestLoopExit (int action, int part)
{
    const juce::SpinLock::ScopedLockType sl (lock);

    if (! transportState.playing)
        return;

    transportState.pending = action;
    transportState.pendingPart = part;
}

void ShowGraph::locate (int entry, double secondsInSong)
{
    const juce::SpinLock::ScopedLockType sl (lock);

    if (compiled == nullptr || ! juce::isPositiveAndBelow (entry, (int) compiled->entryTimings.size()))
        return;

    transportState.entry = entry;
    transportState.seconds = juce::jlimit (0.0, compiled->entryTimings[(size_t) entry].lengthSeconds, secondsInSong);
    transportState.clearPending();   // un saut annule toute sortie de boucle en attente
    locatePending = true;
}
