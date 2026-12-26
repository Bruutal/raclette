#pragma once

#include "Modules.h"

/*
    Sample launcher : une touche de pad façon MPC.

      - Une note MIDI (et un canal, ou tous) déclenche les samples de la touche.
      - Chaque sample a sa plage de vélocité : une note joue tous ceux dont la plage contient sa
        vélocité (couches superposées, ou une couche par nuance).
      - Un sample peut être décalé (le son part plus tard, ou son début est sauté) et avoir une
        enveloppe de volume (points reliés par des droites, ancrés au son).
      - Les samples (WAV, MP3…) sont décodés en mémoire par ShowEngine, sur le thread de
        l'interface, puis confiés au module en une fois (setSamples). Le thread audio ne lit
        que de la mémoire : rien de bloquant.
      - Réglages = paramètres ordinaires (MIDI learn, snapshots, automation) : note, canal,
        volume, sensibilité à la vélocité, note-off qui arrête le son, une seule voix.
      - La liste des samples, le texte et la couleur de la touche sont dans le modèle (la node).
*/
namespace rc::modules
{
    /** Un fichier décodé en mémoire (partagé entre les samples qui l'utilisent). */
    struct SampleAudio
    {
        juce::AudioBuffer<float> buffer;
        double sampleRate = 48000.0;
    };

    /** Un point de l'enveloppe de volume d'un sample. */
    struct EnvelopePoint
    {
        double position = 0.0;    // échantillons depuis le début du fichier
        float gain = 1.0f;
    };

    class SampleLauncherModule : public ModuleNode
    {
    public:
        /** Un sample de la touche, prêt à jouer. */
        struct Layer
        {
            std::shared_ptr<const SampleAudio> audio;
            int velocityLow = 1, velocityHigh = 127;
            float gain = 1.0f;
            double offsetSeconds = 0.0;             // > 0 : part plus tard ; < 0 : début sauté
            std::vector<EnvelopePoint> envelope;    // triée ; vide : 100 % partout
        };

        SampleLauncherModule (ShowGraph&, const juce::String& nodeId);

        void prepareToPlay (double sampleRate, int blockSize) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        /** Éditeur (fourni par l'interface, qui connaît le show). */
        inline static std::function<juce::AudioProcessorEditor* (SampleLauncherModule&)> editorFactory;
        bool hasEditor() const override                 { return true; }
        juce::AudioProcessorEditor* createEditor() override
        {
            return editorFactory != nullptr ? editorFactory (*this) : ModuleNode::createEditor();
        }

        const juce::String& getNodeId() const noexcept  { return nodeId; }

        // --- Thread de l'interface ----------------------------------------------------
        /** Remplace les samples (les voix en cours s'arrêtent). Les anciens sont libérés ici. */
        void setSamples (std::vector<Layer>);

        /** Signature des samples chargés (ShowEngine ne recharge que s'ils ont changé). */
        juce::String loadedSignature;

        /** Joue la touche tout de suite (aperçu dans l'éditeur). */
        void preview (int velocity)                     { pendingPreview = juce::jlimit (1, 127, velocity); }

        /** Nombre de déclenchements depuis la création (la touche s'allume quand il change). */
        int getHitCount() const noexcept                { return hits.load(); }
        int getLastVelocity() const noexcept            { return lastVelocity.load(); }

        int getNote() const                             { return note->get(); }

        /** « Apprendre » (éditeur) : la prochaine note reçue sur l'entrée, -1 sinon. */
        void setLearning (bool shouldLearn)             { learning = shouldLearn; if (! shouldLearn) learnedNote = -1; }
        int takeLearnedNote()                           { return learnedNote.exchange (-1); }

        juce::AudioParameterInt* note = nullptr;
        juce::AudioParameterInt* channel = nullptr;     // 0 : tous
        juce::AudioParameterFloat* volume = nullptr;
        juce::AudioParameterBool* velocitySensitive = nullptr;
        juce::AudioParameterBool* noteOffStops = nullptr;
        juce::AudioParameterBool* monophonic = nullptr;

    private:
        struct Voice
        {
            const Layer* layer = nullptr;
            double position = 0.0, step = 1.0;   // position négative : le son n'a pas encore commencé
            int envelopeIndex = 0;    // premier point de l'enveloppe après la position
            int fadeInLeft = 0;       // début sauté : court fondu contre le clic (échantillons restants)
            float gain = 1.0f;
            int fadeLeft = -1;        // >= 0 : en train de s'éteindre (échantillons restants)
            juce::uint32 age = 0;
        };

        void trigger (int velocity);
        void releaseAll (bool immediately);
        void render (juce::AudioBuffer<float>&, int start, int count);

        static constexpr int maxVoices = 32;

        const juce::String nodeId;
        juce::SpinLock layersLock;
        std::vector<Layer> layers;      // remplacés sous verrou (le thread audio le prend en essai)

        Voice voices[maxVoices];
        int numVoices = 0;
        juce::uint32 voiceCounter = 0;
        double currentRate = 48000.0;
        int fadeSamples = 240, fadeInSamples = 48;
        juce::SmoothedValue<float> masterGain { 1.0f };

        std::atomic<int> pendingPreview { 0 };
        std::atomic<bool> learning { false };
        std::atomic<int> learnedNote { -1 };
        std::atomic<int> hits { 0 }, lastVelocity { 0 };
    };
}
