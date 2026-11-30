#pragma once

#include "ShowGraph.h"
#include "Recording.h"

namespace ls::nodes
{
    //==========================================================================
    /** Paramètres dont la valeur de référence est aussi dans le modèle (volume de
        piste, mute, clic, bypass). Quand le MIDI les modifie, `changed` passe à vrai :
        ShowEngine recopie alors la valeur dans le modèle (sans historique d'annulation). */
    class SyncedFloatParameter : public juce::AudioParameterFloat
    {
    public:
        using juce::AudioParameterFloat::AudioParameterFloat;
        std::atomic<bool> changed { false };

    protected:
        void valueChanged (float) override   { changed = true; }
    };

    class SyncedBoolParameter : public juce::AudioParameterBool
    {
    public:
        using juce::AudioParameterBool::AudioParameterBool;
        std::atomic<bool> changed { false };

    protected:
        void valueChanged (bool) override    { changed = true; }
    };

    //==========================================================================
    /** Applique, au début d'un bloc, ce que la timeline et les snapshots imposent aux
        paramètres de la node qui la possède. Chaque node ne touche que ses propres paramètres.

          1. le snapshot rappelé pendant ce bloc, s'il y en a un ;
          2. l'automation de la chanson en cours (en lecture seulement), qui l'emporte.

        L'automation n'écrit un paramètre que quand la valeur de la courbe change (ou après
        un saut, un changement de chanson, un rappel de snapshot) : sur une portion plate,
        le paramètre reste réglable à la main ou en MIDI. */
    class SnapshotTarget
    {
    public:
        explicit SnapshotTarget (juce::String id) : nodeId (std::move (id))
        {
            resetAutomation();
        }

        /** getParameter (indice) : paramètre de la node, dans l'ordre de ShowEngine::getParameters. */
        template <typename GetParameter>
        void apply (const playback::BlockContext& ctx, GetParameter&& getParameter)
        {
            applySnapshot (ctx, getParameter);
            applyAutomation (ctx, getParameter);
        }

    private:
        template <typename GetParameter>
        void applyAutomation (const playback::BlockContext& ctx, GetParameter& getParameter)
        {
            auto* show = ctx.show;
            if (show == nullptr)
                return;

            if (show != automationShow)
            {
                automationShow = show;
                automationIndex = -1;
                resetAutomation();   // nouvelle compilation : tout est réappliqué

                for (size_t i = 0; i < show->automation.size(); ++i)
                    if (show->automation[i].nodeId == nodeId)
                        automationIndex = (int) i;
            }

            if (automationIndex < 0 || ctx.numSegments == 0)
            {
                automationPlaying = false;
                return;
            }

            // Position : début du dernier segment (la nouvelle chanson s'il y a eu une transition)
            auto& seg = ctx.segments[ctx.numSegments - 1];
            auto songIndex = ctx.songIndexOfEntry (seg.entry);
            auto& bySong = show->automation[(size_t) automationIndex].lanesBySong;

            auto continuous = automationPlaying && seg.entry == lastEntry
                                && std::abs (seg.startSeconds - lastEndSeconds) < 2.0 / ctx.sampleRate;

            if (! continuous || ctx.recallSnapshot >= 0)
                resetAutomation();

            automationPlaying = true;
            lastEntry = seg.entry;
            lastEndSeconds = seg.startSeconds + seg.numSamples / ctx.sampleRate;

            if (! juce::isPositiveAndBelow (songIndex, (int) bySong.size()))
                return;

            auto& lanes = bySong[(size_t) songIndex];

            for (size_t k = 0; k < lanes.size(); ++k)
            {
                auto& lane = lanes[k];
                if (lane.points.empty())
                    continue;

                auto value = valueAt (lane.points, seg.startSeconds);

                if (k < (size_t) maxLanes)
                {
                    if (value == lastValues[k])
                        continue;   // courbe plate : on laisse la main
                    lastValues[k] = value;
                }

                if (auto* parameter = getParameter (lane.paramIndex))
                    if (std::abs (parameter->getValue() - value) > 1.0e-6f)
                        parameter->setValueNotifyingHost (value);
            }
        }

        static float valueAt (const std::vector<std::pair<double, float>>& points, double seconds)
        {
            auto it = std::upper_bound (points.begin(), points.end(), seconds,
                                        [] (double s, const std::pair<double, float>& p) { return s < p.first; });

            if (it == points.begin())   return points.front().second;
            if (it == points.end())     return points.back().second;

            auto& b = *it;
            auto& a = *std::prev (it);
            auto span = b.first - a.first;
            return span <= 0.0 ? b.second : a.second + (b.second - a.second) * (float) ((seconds - a.first) / span);
        }

        void resetAutomation()
        {
            std::fill (std::begin (lastValues), std::end (lastValues), -1.0f);
        }

        template <typename GetParameter>
        void applySnapshot (const playback::BlockContext& ctx, GetParameter& getParameter)
        {
            auto* show = ctx.show;

            if (ctx.recallSnapshot < 0 || show == nullptr || show->snapshotNodes == nullptr)
                return;

            auto& nodes = *show->snapshotNodes;

            if (show != cachedShow)
            {
                cachedShow = show;
                cachedIndex = -1;

                for (size_t i = 0; i < nodes.size(); ++i)
                    if (nodes[i].nodeId == nodeId)
                        cachedIndex = (int) i;
            }

            if (cachedIndex < 0)
                return;

            auto& bySnapshot = nodes[(size_t) cachedIndex].valuesBySnapshot;

            if (! juce::isPositiveAndBelow (ctx.recallSnapshot, (int) bySnapshot.size()))
                return;

            for (auto& [index, value] : bySnapshot[(size_t) ctx.recallSnapshot])
                if (auto* parameter = getParameter (index))
                    if (std::abs (parameter->getValue() - value) > 1.0e-6f)
                        parameter->setValueNotifyingHost (value);
        }

        juce::String nodeId;
        const playback::CompiledShow* cachedShow = nullptr;
        int cachedIndex = -1;

        // Automation (thread audio)
        static constexpr int maxLanes = 64;
        const playback::CompiledShow* automationShow = nullptr;
        int automationIndex = -1;
        bool automationPlaying = false;
        int lastEntry = -1;
        double lastEndSeconds = 0.0;
        float lastValues[maxLanes];
    };

    /** Volume en dB, de -60 à +12, centré visuellement sur -12 dB. */
    SyncedFloatParameter* makeVolumeParameter (const juce::String& id, const juce::String& name);

    //==========================================================================
    /** Base des nodes internes de LiveStage : tout le code d'AudioProcessor
        sans intérêt pour nous (programmes, éditeur, état…). */
    class BasicNode : public juce::AudioProcessor
    {
    public:
        BasicNode (const juce::String& name, int numInputs, int numOutputs, bool midiIn, bool midiOut);

        const juce::String getName() const override                  { return nodeName; }
        void prepareToPlay (double, int) override                     {}
        void releaseResources() override                              {}
        double getTailLengthSeconds() const override                  { return 0.0; }
        bool acceptsMidi() const override                             { return acceptsMidiFlag; }
        bool producesMidi() const override                            { return producesMidiFlag; }
        juce::AudioProcessorEditor* createEditor() override           { return nullptr; }
        bool hasEditor() const override                               { return false; }
        int getNumPrograms() override                                 { return 1; }
        int getCurrentProgram() override                              { return 0; }
        void setCurrentProgram (int) override                         {}
        const juce::String getProgramName (int) override              { return {}; }
        void changeProgramName (int, const juce::String&) override    {}
        void getStateInformation (juce::MemoryBlock&) override        {}
        void setStateInformation (const void*, int) override          {}

    private:
        static BusesProperties makeBuses (int numInputs, int numOutputs);

        juce::String nodeName;
        bool acceptsMidiFlag, producesMidiFlag;
    };

    //==========================================================================
    /** Remplaçante d'un plugin ou d'un module en « arrêt forcé » : le vrai processeur est
        déchargé de la mémoire. Mêmes broches que lui, signal direct (entrée n -> sortie n,
        MIDI tel quel), aucun paramètre : rien ne peut la piloter (MIDI, macro, snapshot,
        automation). Seule une action manuelle dans le rack rétablit la node. */
    class StoppedNode : public BasicNode
    {
    public:
        StoppedNode (const juce::String& name, int numInputs, int numOutputs, bool midiIn, bool midiOut)
            : BasicNode (name, numInputs, numOutputs, midiIn, midiOut) {}

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            // Les entrées occupent déjà les premiers canaux : il suffit d'effacer le reste.
            for (int ch = getTotalNumInputChannels(); ch < buffer.getNumChannels(); ++ch)
                buffer.clear (ch, 0, buffer.getNumSamples());

            if (! producesMidi())
                midi.clear();
        }
    };

    //==========================================================================
    /** Node d'une piste audio de la timeline : entrée stéréo (enregistrement, écoute), sortie stéréo. */
    class TrackNode : public BasicNode
    {
    public:
        TrackNode (ShowGraph&, const juce::String& nodeId, juce::String trackId);

        /** Thread de l'interface : prise en cours (nullptr : aucune). Au retour de
            setTake (nullptr), le thread audio ne touche plus l'ancienne prise. */
        void setTake (recording::TakeWriter*);

        const juce::String& getTrackId() const noexcept   { return trackId; }

        SyncedFloatParameter& getVolume() noexcept        { return *volumeParam; }
        SyncedBoolParameter&  getMute() noexcept          { return *muteParam; }

        void prepareToPlay (double sampleRate, int) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    private:
        int findTrackIndex (const playback::CompiledShow&);

        ShowGraph& graph;
        const juce::String trackId;

        const playback::CompiledShow* cachedShow = nullptr;
        int cachedIndex = -1;
        juce::SmoothedValue<float> volume { 1.0f };

        SyncedFloatParameter* volumeParam = nullptr;
        SyncedBoolParameter*  muteParam = nullptr;
        SnapshotTarget snapshot;

        juce::AudioBuffer<float> input;     // copie de l'entrée (le tampon sert aussi de sortie)
        juce::SpinLock takeLock;
        recording::TakeWriter* take = nullptr;
    };

    //==========================================================================
    /** Node d'une piste MIDI de la timeline : sortie MIDI seulement.

        Les notes en cours sont suivies : un saut, une boucle, l'arrêt, un mute ou une
        modification du contenu pendant la lecture les relâchent (pas de note bloquée).
        Après un saut, les derniers CC et Program Change précédant la nouvelle position
        sont renvoyés (« chase ») : le son est celui attendu à cet endroit. */
    class MidiTrackNode : public BasicNode
    {
    public:
        MidiTrackNode (ShowGraph&, const juce::String& nodeId, juce::String trackId);

        void prepareToPlay (double, int) override   { incoming.ensureSize (4096); }

        const juce::String& getTrackId() const noexcept   { return trackId; }
        SyncedBoolParameter& getMute() noexcept           { return *muteParam; }

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        /** Thread de l'interface : message joué immédiatement (aperçu dans l'éditeur MIDI). */
        void sendPreview (const juce::MidiMessage&);

        /** Thread de l'interface : prise MIDI en cours (nullptr : aucune). */
        void setTake (recording::MidiTake*);

    private:
        int  findTrackIndex (const playback::CompiledShow&);
        void releaseAll (juce::MidiBuffer&, int offset);
        void chase (juce::MidiBuffer&, const playback::CompiledMidiTrack&, double beforeSeconds, int offset);
        void emit (juce::MidiBuffer&, const playback::CompiledMidiEvent&, int offset);

        ShowGraph& graph;
        const juce::String trackId;
        SyncedBoolParameter* muteParam = nullptr;
        SnapshotTarget snapshot;

        const playback::CompiledShow* cachedShow = nullptr;
        int cachedIndex = -1;

        // Suivi de lecture (thread audio)
        bool playing = false;
        int lastEntry = -1;
        double lastEndSeconds = 0.0;
        juce::int64 lastHash = 0;
        int channel = 1;
        juce::uint8 activeNotes[128] {};
        bool sustainOn = false;

        // Entrée MIDI : thru (piste armée), enregistrement
        juce::MidiBuffer incoming;
        juce::SpinLock takeLock;
        recording::MidiTake* take = nullptr;

        // Aperçu : file sans verrou, interface -> audio
        struct PreviewMessage { juce::uint8 bytes[3]; int size; };
        static constexpr int previewCapacity = 256;
        juce::AbstractFifo previewFifo { previewCapacity };
        PreviewMessage previewMessages[previewCapacity];
    };

    //==========================================================================
    /** Node du clic : sortie audio stéréo (échantillons WAV ou sons par défaut)
        et sortie MIDI (une note par temps, accentuée en début de mesure). */
    class ClickNode : public BasicNode
    {
    public:
        ClickNode (ShowGraph&, const juce::String& nodeId);

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        SyncedBoolParameter&  getEnabled() noexcept       { return *enabledParam; }
        SyncedFloatParameter& getVolume() noexcept        { return *volumeParam; }

    private:
        struct Trigger { int offset; bool accent; };
        struct PendingNoteOff { int channel, note, samplesLeft; };

        ShowGraph& graph;
        SyncedBoolParameter*  enabledParam = nullptr;
        SyncedFloatParameter* volumeParam = nullptr;
        SnapshotTarget snapshot;

        // Voix en cours (un nouveau clic coupe le précédent)
        std::shared_ptr<const playback::ClickSample> voiceSample;
        double voicePosition = 0.0;

        static constexpr int maxTriggers = 64, maxPending = 16;
        Trigger triggers[maxTriggers];
        PendingNoteOff pending[maxPending];
        int numPending = 0;
    };
}
