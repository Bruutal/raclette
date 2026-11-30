#pragma once

#include "Modules.h"

/*
    Séquenceurs MIDI du rack. Ils suivent le transport : ils jouent pendant la lecture, calés
    sur la position dans la chanson (le même passage donne toujours le même motif), et se
    taisent à l'arrêt. Leurs réglages sont lus sans verrou par le thread audio.
*/
namespace ls::modules
{
    //==========================================================================
    /** Horloge commune : pas réguliers en temps (noires), relâchement des notes, sauts. */
    class StepClock
    {
    public:
        struct Step { juce::int64 index; double beat; int offset; };

        /** À appeler une fois par bloc : relâche tout si le transport saute ou s'arrête. */
        void beginBlock (const playback::BlockContext&, juce::MidiBuffer& out);

        /** Pas de longueur stepBeats qui tombent dans le segment s du bloc. */
        template <typename OnStep>
        void forEachStep (const playback::BlockContext& ctx, int s, double stepBeats, OnStep&& onStep)
        {
            auto& seg = ctx.segments[s];
            auto* song = ctx.songOf (seg);
            if (song == nullptr || stepBeats <= 0.0)
                return;

            auto t0 = seg.startSeconds, t1 = t0 + seg.numSamples / ctx.sampleRate;
            auto b0 = musical::secondsToBeat (song->tempo, t0), b1 = musical::secondsToBeat (song->tempo, t1);

            for (auto k = (juce::int64) std::ceil (b0 / stepBeats - 1.0e-9); (double) k * stepBeats < b1; ++k)
            {
                auto beat = (double) k * stepBeats;
                auto offset = seg.startSample + (int) std::llround ((musical::beatToSeconds (song->tempo, beat) - t0) * ctx.sampleRate);
                onStep (Step { k, beat, juce::jlimit (seg.startSample, seg.startSample + seg.numSamples - 1, offset) });
            }
        }

        /** Note jouée maintenant, relâchée à offBeat (temps dans la chanson). */
        void noteOn (juce::MidiBuffer& out, int offset, int channel, int note, int velocity, double offBeat, int entry, int tag = -1);

        /** Note-off arrivés à échéance dans le segment s. tag >= 0 : aussi recopiés via onOff. */
        template <typename OnOff>
        void releaseDue (const playback::BlockContext& ctx, int s, juce::MidiBuffer& out, OnOff&& onOff)
        {
            auto& seg = ctx.segments[s];
            auto* song = ctx.songOf (seg);
            if (song == nullptr)
                return;

            auto t1 = seg.startSeconds + seg.numSamples / ctx.sampleRate;
            auto b1 = musical::secondsToBeat (song->tempo, t1);

            for (int i = 0; i < numPending;)
            {
                auto& p = pending[i];

                if (p.entry == seg.entry && p.beat < b1)
                {
                    auto offset = seg.startSample + (int) std::llround ((musical::beatToSeconds (song->tempo, p.beat) - seg.startSeconds) * ctx.sampleRate);
                    offset = juce::jlimit (seg.startSample, seg.startSample + seg.numSamples - 1, offset);
                    auto message = juce::MidiMessage::noteOff (p.channel, p.note);
                    out.addEvent (message, offset);
                    onOff (p.tag, message, offset);
                    pending[i] = pending[--numPending];
                }
                else
                {
                    ++i;
                }
            }
        }

        /** Tout relâcher (arrêt, saut, module coupé). */
        template <typename OnOff>
        void releaseAll (juce::MidiBuffer& out, int offset, OnOff&& onOff)
        {
            for (int i = 0; i < numPending; ++i)
            {
                auto message = juce::MidiMessage::noteOff (pending[i].channel, pending[i].note);
                out.addEvent (message, offset);
                onOff (pending[i].tag, message, offset);
            }

            numPending = 0;
        }

        bool hasDiscontinuity() const noexcept   { return discontinuity; }

    private:
        struct Pending { int channel, note, entry, tag; double beat; };
        static constexpr int maxPending = 512;
        Pending pending[maxPending];
        int numPending = 0;

        bool playing = false, discontinuity = false;
        int lastEntry = -1;
        double lastEnd = 0.0;
    };

    //==========================================================================
    /** Séquenceur à grille, façon boîte à rythmes : une ligne par note, une colonne par pas. */
    class StepSequencerModule : public ModuleNode
    {
    public:
        static constexpr int maxRows = 16, maxSteps = 32;

        struct Resolution { const char* label; double beats; };
        static constexpr Resolution resolutions[] = {
            { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 },
            { "1/8 triolet", 1.0 / 3.0 }, { "1/16 triolet", 1.0 / 6.0 }
        };

        StepSequencerModule (ShowGraph&, const juce::String& nodeId);

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;

        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void* data, int size) override;

        // Réglages (interface ; lus par le thread audio)
        std::atomic<int> numRows { 8 }, numSteps { 16 }, resolution { 2 }, channel { 10 }, gatePercent { 50 };
        std::atomic<int> notes[maxRows];
        std::atomic<int> cells[maxRows * maxSteps];   // vélocité, 0 = éteint
        std::atomic<int> currentStep { -1 };          // pas en cours (affichage), -1 : arrêt

        juce::AudioParameterBool* enabled = nullptr;

    private:
        StepClock clock;
    };

    //==========================================================================
    /** Séquenceur euclidien : des « cercles » indépendants, sans tenir compte de la signature.
        Chaque cercle découpe une mesure de 4 temps en n pas et y répartit k coups au mieux
        (rythme euclidien), avec une rotation. Chaque cercle a sa propre sortie MIDI. */
    class EuclideanModule : public ModuleNode,
                            public MultiMidiOutput
    {
    public:
        static constexpr int maxCircles = 16, maxSteps = 32;

        struct Circle
        {
            std::atomic<int> steps { 8 }, pulses { 3 }, rotation { 0 }, note { 36 }, velocity { 100 }, channel { 10 };
            std::atomic<bool> muted { false };
            std::atomic<int> currentStep { -1 };
        };

        EuclideanModule (ShowGraph&, const juce::String& nodeId, int numCircles);

        void prepareToPlay (double, int) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;

        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void* data, int size) override;

        int getNumCircles() const noexcept        { return numCircles; }
        Circle& getCircle (int i) noexcept        { return circles[(size_t) i]; }

        /** Le pas i d'un cercle (n pas, k coups, rotation r) est-il un coup ? */
        static bool isHit (int i, int n, int k, int r)
        {
            if (n <= 0 || k <= 0)
                return false;

            k = juce::jmin (k, n);
            auto j = ((i + r) % n + n) % n;
            return (j * k) % n < k;
        }

        // MultiMidiOutput
        int getNumExtraMidiOutputs() const override                     { return numCircles; }
        juce::String getExtraMidiOutputName (int index) const override  { return juce::String (index + 1); }
        const juce::MidiBuffer& getExtraMidiOutput (int index) const override
        {
            return perCircle[(size_t) juce::jlimit (0, maxCircles - 1, index)];
        }

        juce::AudioParameterBool* enabled = nullptr;

    private:
        const int numCircles;
        std::array<Circle, maxCircles> circles;
        std::array<juce::MidiBuffer, maxCircles> perCircle;
        StepClock clock;
    };
}
