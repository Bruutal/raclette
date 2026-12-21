#pragma once

/*
    Données « compilées » du show, lues par le thread audio.

    Le thread de l'interface fabrique un CompiledShow à chaque modification du
    modèle, puis le publie dans le graphe (ShowGraph::setCompiledShow). Une fois
    publié, un CompiledShow n'est plus jamais modifié : le thread audio le lit
    sans verrou et sans risque. L'ancien est conservé quelques secondes avant
    d'être libéré (ShowEngine), le temps que le thread audio l'ait lâché.

    Seul EventStream a un état mutable (position de lecture, interpolateurs),
    uniquement touché par le thread audio.
*/

#include <juce_audio_formats/juce_audio_formats.h>
#include "../Model/MusicalTime.h"
#include "TransportLogic.h"

namespace rc::playback
{
    //==========================================================================
    /** Lecture en streaming d'un événement audio, avec conversion de fréquence.

        Le fichier est lu par un thread disque (BufferingAudioReader). Les points où
        la lecture peut sauter (début de l'événement, début d'une partie en boucle)
        sont gardés en mémoire sur quelques secondes : lancement et rebouclage sont
        immédiats, le disque a le temps de reprendre la suite. Un autre saut au milieu
        d'un événement peut produire quelques millisecondes de silence. */
    class EventStream
    {
    public:
        EventStream (std::unique_ptr<juce::AudioFormatReader> source, juce::int64 offsetSamples,
                     juce::TimeSliceThread& diskThread, double secondsToBuffer,
                     const std::vector<double>& jumpPoints = {}, double preloadSeconds = 0.0)
        {
            fileRate = source->sampleRate;
            numFileChannels = (int) source->numChannels;

            auto length = juce::jmax ((juce::int64) 0, source->lengthInSamples - offsetSamples);
            auto* subsection = new juce::AudioSubsectionReader (source.release(), offsetSamples, length, true);

            // Passages gardés en mémoire (lus ici, avant que le thread disque ne s'en serve)
            for (auto point : jumpPoints)
            {
                auto start = (juce::int64) (point * fileRate);
                auto count = (int) juce::jmin ((juce::int64) (preloadSeconds * fileRate), length - start);

                if (start < 0 || count <= 0)
                    continue;

                Preloaded p;
                p.range = { start, start + count };
                p.buffer.setSize (2, count);
                subsection->read (&p.buffer, 0, count, start, true, true);
                preloaded.push_back (std::move (p));
            }

            reader = std::make_unique<juce::BufferingAudioReader> (subsection, diskThread,
                                                                   (int) (secondsToBuffer * fileRate));
            reader->setReadTimeout (0);   // jamais bloquant : silence si les données ne sont pas prêtes

            inputScratch.setSize (2, scratchSize);
            outputScratch.setSize (2, scratchSize);
        }

        /** Mélange (ajoute) dans `out` n échantillons à partir de outStart.
            positionInEvent : secondes depuis le début de l'événement.
            gainAt : gain (fondus compris) en fonction de la position en secondes. */
        template <typename GainFunction>
        void render (juce::AudioBuffer<float>& out, int outStart, int n, double positionInEvent,
                     double outRate, GainFunction&& gainAt)
        {
            if (fileRate <= 0.0 || outRate <= 0.0)
                return;

            auto ratio = fileRate / outRate;
            auto outIndex = (juce::int64) std::llround (positionInEvent * outRate);

            // Discontinuité (saut, première lecture) : on se repositionne.
            // Tolérance d'un échantillon pour les arrondis entre deux blocs.
            if (std::abs (outIndex - expectedOutIndex) > 1)
            {
                for (auto& i : interpolators)
                    i.reset();

                readPosition = (juce::int64) (positionInEvent * fileRate);
            }

            auto maxOutPerChunk = juce::jmax (1, (int) ((scratchSize - 16) / ratio));
            auto numOutChannels = juce::jmin (2, out.getNumChannels());
            int done = 0;

            while (done < n)
            {
                auto chunk  = juce::jmin (n - done, maxOutPerChunk);
                auto needed = juce::jmin (scratchSize, (int) std::ceil (chunk * ratio) + 8);

                readSource (needed);

                if (numFileChannels == 1)   // fichier mono : même signal à gauche et à droite
                    inputScratch.copyFrom (1, 0, inputScratch, 0, 0, needed);

                int consumed = 0;
                for (int ch = 0; ch < 2; ++ch)
                    consumed = interpolators[ch].process (ratio, inputScratch.getReadPointer (ch),
                                                          outputScratch.getWritePointer (ch), chunk);

                readPosition += consumed;

                for (int i = 0; i < chunk; ++i)
                {
                    auto gain = gainAt (positionInEvent + (done + i) / outRate);

                    for (int ch = 0; ch < numOutChannels; ++ch)
                        out.addSample (ch, outStart + done + i, outputScratch.getSample (ch, i) * gain);
                }

                done += chunk;
            }

            expectedOutIndex = outIndex + n;
        }

    private:
        static constexpr int scratchSize = 16384;

        struct Preloaded
        {
            juce::Range<juce::int64> range;     // échantillons du fichier, depuis le début de l'événement
            juce::AudioBuffer<float> buffer;    // deux canaux, comme inputScratch
        };

        /** Lit `needed` échantillons à partir de readPosition dans inputScratch :
            depuis la mémoire si possible, sinon depuis le thread disque. */
        void readSource (int needed)
        {
            auto pos = readPosition;
            int done = 0;

            while (done < needed)
            {
                const Preloaded* hit = nullptr;

                for (auto& p : preloaded)
                    if (p.range.contains (pos))
                        hit = &p;

                if (hit != nullptr)
                {
                    auto count = (int) juce::jmin ((juce::int64) (needed - done), hit->range.getEnd() - pos);
                    auto from = (int) (pos - hit->range.getStart());

                    for (int ch = 0; ch < 2; ++ch)
                        inputScratch.copyFrom (ch, done, hit->buffer, ch, from, count);

                    // Le disque prépare la suite du passage en mémoire.
                    reader->read (&touchScratch, 0, 1, hit->range.getEnd(), true, true);

                    done += count;
                    pos += count;
                    continue;
                }

                // Depuis le disque, jusqu'au prochain passage en mémoire
                auto end = pos + (needed - done);

                for (auto& p : preloaded)
                    if (p.range.getStart() > pos)
                        end = juce::jmin (end, p.range.getStart());

                auto count = (int) (end - pos);
                reader->read (&inputScratch, done, count, pos, true, true);
                done += count;
                pos += count;
            }
        }

        std::vector<Preloaded> preloaded;
        juce::AudioBuffer<float> touchScratch { 2, 1 };

        std::unique_ptr<juce::BufferingAudioReader> reader;
        double fileRate = 0.0;
        int numFileChannels = 0;

        juce::AudioBuffer<float> inputScratch, outputScratch;
        juce::LagrangeInterpolator interpolators[2];
        juce::int64 readPosition = 0;
        juce::int64 expectedOutIndex = -1;

        JUCE_DECLARE_NON_COPYABLE (EventStream)
    };

    //==========================================================================
    struct CompiledEvent
    {
        std::shared_ptr<EventStream> stream;
        double start = 0.0;         // secondes depuis le début de la chanson
        double length = 0.0;        // secondes (déjà coupée à la fin de la chanson)
        float  gain = 1.0f;
        double fadeIn = 0.0, fadeOut = 0.0;

        float gainAt (double t) const noexcept
        {
            auto g = gain;

            if (fadeIn > 0.0 && t < fadeIn)
                g *= (float) juce::jmax (0.0, t / fadeIn);

            if (fadeOut > 0.0 && t > length - fadeOut)
                g *= (float) juce::jmax (0.0, (length - t) / fadeOut);

            return g;
        }
    };

    struct CompiledTrack
    {
        juce::String id;
        float gain = 1.0f;
        bool mute = false, solo = false;
        bool midi = false;
        int midiChannel = 1;
        bool soloAudible = true;    // faux si une autre piste de sa chanson est en solo
        bool armed = false, monitor = false;
    };

    /** Message MIDI d'une piste MIDI, à une position de la chanson. */
    struct CompiledMidiEvent
    {
        enum Order : juce::uint8 { noteOff = 0, program = 1, controller = 2, noteOn = 3 };

        double seconds = 0.0;           // depuis le début de la chanson
        juce::uint8 bytes[3] {};
        juce::uint8 order = noteOn;     // à position égale : note-off, PC, CC, puis note-on

        bool operator< (const CompiledMidiEvent& other) const noexcept
        {
            return seconds < other.seconds || (seconds == other.seconds && order < other.order);
        }
    };

    struct CompiledMidiTrack
    {
        std::vector<CompiledMidiEvent> events;   // triés
        juce::int64 contentHash = 0;             // pour savoir si le contenu a changé d'une compilation à l'autre
    };

    /** Rappel de snapshot à une position de la chanson (début de chanson, de partie). */
    struct RecallPoint
    {
        double seconds = 0.0;
        int snapshot = -1;
    };

    struct CompiledSong
    {
        std::vector<RecallPoint> recalls;        // triés par position
        std::vector<musical::TempoPoint> tempo;
        musical::SongTimeline timeline { {}, 1 };
        double lengthSeconds = 0.0;
        std::vector<std::vector<CompiledEvent>> eventsByTrack;   // même ordre que CompiledShow::tracks
        std::vector<CompiledMidiTrack> midiByTrack;              // idem (vide pour une piste audio)
    };

    struct ClickSample
    {
        juce::AudioBuffer<float> buffer;    // mono
        double sampleRate = 48000.0;
    };

    struct CompiledClick
    {
        bool enabled = false;                 // interrupteur général (audio et MIDI)
        bool audioEnabled = true;             // son du clic (désactivable pour ne garder que le MIDI)
        float gain = 1.0f;
        std::shared_ptr<const ClickSample> accent, beat;

        bool midiEnabled = false;
        int midiChannel = 10;
        int accentNote = 76, beatNote = 77;
        juce::uint8 accentVelocity = 127, beatVelocity = 100;
    };

    struct CompiledShow
    {
        std::vector<CompiledTrack> tracks;   // pistes de toutes les chansons

        std::vector<CompiledSong> songs;
        std::vector<int> entrySongs;                     // entrée de setlist -> chanson
        std::vector<transport::EntryTiming> entryTimings; // entrée de setlist -> durée, fin, suivante

        CompiledClick click;

        /** Plugins actifs seulement dans certaines chansons (les autres sont toujours actifs). */
        struct PluginActivity
        {
            juce::String nodeId;
            std::vector<char> activeBySong;      // indexé comme songs
        };

        std::vector<PluginActivity> pluginActivity;

        /** Valeurs des snapshots, par node : chaque node applique les siennes à ses
            propres paramètres (aucun pointeur partagé : une node retirée ne risque rien). */
        struct SnapshotNode
        {
            juce::String nodeId;
            std::vector<std::vector<std::pair<int, float>>> valuesBySnapshot;   // (indice de paramètre, valeur)
        };

        std::shared_ptr<const std::vector<SnapshotNode>> snapshotNodes;   // partagé entre compilations
        int numSnapshots = 0;

        /** Automation, par node (même principe que les snapshots : chaque node lit les siennes). */
        struct AutomationLane
        {
            int paramIndex = -1;                                // dans l'ordre de ShowEngine::getParameters
            std::vector<std::pair<double, float>> points;       // (secondes depuis le début de la chanson, valeur 0..1), triés
        };

        struct AutomationNode
        {
            juce::String nodeId;
            std::vector<std::vector<AutomationLane>> lanesBySong;   // indexé comme songs
        };

        std::vector<AutomationNode> automation;
    };

    //==========================================================================
    /** Ce que le graphe fournit à chaque node pendant un bloc audio. */
    struct BlockContext
    {
        static constexpr int maxSegments = 8;

        const CompiledShow* show = nullptr;
        double sampleRate = 48000.0;
        int numSegments = 0;
        transport::Segment segments[maxSegments];
        int currentEntry = 0;       // entrée du transport après ce bloc (utile quand il est arrêté)
        int recallSnapshot = -1;    // snapshot à appliquer au début de ce bloc, -1 : aucun
        bool panic = false;         // mode panique : toutes les notes coupées, queues effacées

        /** Coupe tout sur les 16 canaux (notes, son, sustain). */
        static void addPanicMessages (juce::MidiBuffer& midi, int samplePosition)
        {
            for (int channel = 1; channel <= 16; ++channel)
            {
                midi.addEvent (juce::MidiMessage::controllerEvent (channel, 64, 0), samplePosition);
                midi.addEvent (juce::MidiMessage::allNotesOff (channel), samplePosition);
                midi.addEvent (juce::MidiMessage::allSoundOff (channel), samplePosition);
            }
        }

        /** Indice (dans show->songs) de la chanson d'une entrée, -1 si aucune. */
        int songIndexOfEntry (int entry) const noexcept
        {
            if (show == nullptr || ! juce::isPositiveAndBelow (entry, (int) show->entrySongs.size()))
                return -1;

            auto index = show->entrySongs[(size_t) entry];
            return juce::isPositiveAndBelow (index, (int) show->songs.size()) ? index : -1;
        }

        const CompiledSong* songOf (const transport::Segment& s) const noexcept
        {
            auto index = songIndexOfEntry (s.entry);
            return index >= 0 ? &show->songs[(size_t) index] : nullptr;
        }
    };
}
