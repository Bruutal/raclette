#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Playback.h"
#include "OutputMeter.h"

/**
    Le graphe audio temps réel de LiveStage.

    C'est un juce::AudioProcessorGraph : il héberge des nodes (plugins VST3/AU,
    entrées/sorties hardware, pistes, clic, et bientôt les modules utilitaires)
    reliés par des connexions audio et MIDI. Le rack éditera ce graphe.

    Il porte aussi le transport : au début de chaque bloc, il fait avancer la
    position (TransportLogic) et prépare un BlockContext que tous les nodes
    lisent pendant le bloc (chanson, position, segments aux frontières).

    Concurrence : le thread de l'interface et le thread audio partagent l'état
    du transport et le pointeur vers le show compilé, protégés par un SpinLock
    tenu quelques nanosecondes de part et d'autre.
*/
class ShowGraph : public juce::AudioProcessorGraph
{
public:
    ShowGraph();

    /** Console des entrées / sorties de l'interface : gains appliqués au tampon du pilote
        avant (entrées) et après (sorties) le graphe, et niveaux crêtes pour les vumètres.
        Indexés par canal physique de l'interface (les 32 premiers). */
    struct Console
    {
        static constexpr int maxChannels = 32, maxMapped = 128;

        std::atomic<float> inputGain[maxChannels], outputGain[maxChannels];   // écrits par la node Console
        std::atomic<float> inputPeak[maxChannels], outputPeak[maxChannels];   // lus (et remis à 0) par l'interface
        std::atomic<int>   inputMap[maxMapped], outputMap[maxMapped];         // canal du tampon -> canal physique, -1 : aucun

        float appliedIn[maxChannels], appliedOut[maxChannels];                // thread audio : rampes sans clic
    };

    Console console;

    /** Activité des entrées de l'interface (audio et MIDI), pour animer les câbles du rack. */
    ls::metering::OutputMeter inputMeter;

    /** LFO : calculés au début de chaque bloc, appliqués aux paramètres affectés. */
    struct Lfo
    {
        struct Target { juce::AudioProcessorParameter* parameter = nullptr; float min = 0.0f, max = 1.0f; };

        int shape = 0;                  // 0 sinus, 1 carré, 2 triangle
        float amplitude = 1.0f, offset = 0.0f, phaseOffset = 0.0f;
        bool synced = true;
        double hz = 1.0, cycleBeats = 4.0;
        std::vector<Target> targets;
    };

    static constexpr int maxLfos = 64;

    /** Thread de l'interface : remplace la table. Au retour, le thread audio n'utilise plus
        l'ancienne (ni ses pointeurs de paramètres). */
    void setLfos (std::vector<Lfo>&&);

    /** Dernière sortie de chaque LFO (0..1), pour l'affichage. */
    float getLfoValue (int index) const noexcept
    {
        return juce::isPositiveAndBelow (index, maxLfos) ? lfoValues[index].load() : 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessorGraph::processBlock;

    /** Contexte du bloc en cours : à lire uniquement depuis processBlock d'un node. */
    const ls::playback::BlockContext& getBlockContext() const noexcept   { return context; }

    // --- Thread de l'interface ------------------------------------------------
    void setCompiledShow (const ls::playback::CompiledShow*);

    ls::transport::State getTransportState() const;
    void play();
    void stop();
    void locate (int entry, double secondsInSong);

    /** Sortie de boucle à la fin du tour en cours (transport::pendingExit ou pendingStop) ;
        part : partie en boucle visée, -1 pour la boucle de la chanson. */
    void requestLoopExit (int action, int part);

    // --- Snapshots ----------------------------------------------------------------
    /** Demande de rappel (interface, Program Change) : appliquée au bloc suivant. */
    std::atomic<int> snapshotRequest { -1 };

    /** Mode panique (thread de l'interface) : au bloc suivant, toutes les notes sont coupées
        partout (plugins, pistes MIDI, sortie MIDI) et les queues des plugins effacées. */
    void panic()                                { ++panicRequests; }

    /** Dernier snapshot rappelé (pour l'affichage), -1 si aucun. */
    int getCurrentSnapshot() const noexcept     { return currentSnapshot.load(); }

private:
    mutable juce::SpinLock lock;
    const ls::playback::CompiledShow* compiled = nullptr;
    ls::transport::State transportState;

    ls::playback::BlockContext context;   // écrit et lu sur le thread audio uniquement
    bool locatePending = false;           // un saut a eu lieu : appliquer le snapshot en vigueur
    std::atomic<int> currentSnapshot { -1 };
    std::atomic<int> panicRequests { 0 };
    int panicSeen = 0;

    int snapshotInEffectAt (int entry, double seconds) const;
    void applyLfos (int numSamples);

    double positionSeconds = 0.0;        // position du transport à la fin du bloc (thread audio)
    juce::SpinLock lfoLock;
    std::vector<Lfo> lfos;
    double lfoPhase[maxLfos] {};
    std::atomic<float> lfoValues[maxLfos] {};
    void processGraph (juce::AudioBuffer<float>&, juce::MidiBuffer&);   // transport + graphe

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShowGraph)
};
