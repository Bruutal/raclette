#pragma once

#include "Nodes.h"
#include <array>
#include "../App/Translation.h"

/**
    Modules utilitaires du rack : Level, Mixer, Router, MIDI Filter.

    Tous leurs réglages sont des paramètres JUCE ordinaires : assignables en MIDI,
    mémorisables dans les snapshots, et enregistrés dans le projet (état du module,
    comme celui d'un plugin). Leur éditeur est l'éditeur générique de JUCE.

    Chaque « entrée » ou « sortie » d'un module est stéréo (2 broches) ou mono
    (1 broche), selon sa configuration. Changer la configuration recrée le module
    en conservant ses réglages.
*/
namespace rc::modules
{
    // Types de modules (propriété moduleType du modèle)
    inline const juce::String level ("level"), mixer ("mixer"), router ("router"), midiFilter ("midiFilter"),
                              recorder ("recorder"), macro ("macro"), stepSequencer ("stepSequencer"),
                              euclidean ("euclidean"), volumeToCc ("volumeToCc"), velocityToCc ("velocityToCc"),
                              midiComp ("midiComp"), sampleLauncher ("sampleLauncher"),
                              // Modules hardware (Engine/HardwareModules.h, créés par ShowEngine)
                              hwAudioIn ("hwAudioIn"), hwAudioOut ("hwAudioOut"), hwMidiIn ("hwMidiIn"), hwMidiOut ("hwMidiOut");

    /** Crée un module ; nullptr si le type est inconnu. midiInputs : enregistreur seulement. */
    std::unique_ptr<juce::AudioProcessor> create (ShowGraph&, const juce::String& nodeId, const juce::String& type,
                                                  int inputs, int outputs, bool stereo, int midiInputs);

    /** Nom lisible d'un type de module. */
    juce::String displayName (const juce::String& type);

    /** Catégories du menu « Ajouter » : modules audio / utilitaires, et modules MIDI
        (ceux-ci sont rouges par défaut dans le rack). */
    juce::StringArray audioModuleTypes();
    juce::StringArray midiModuleTypes();
    bool isMidiModule (const juce::String& type);

    /** Modules hardware : entrées / sorties de l'interface et des appareils MIDI, ports au choix. */
    juce::StringArray hardwareModuleTypes();
    bool isHardwareModule (const juce::String& type);
    bool isHardwareInput (const juce::String& type);   // hwAudioIn, hwMidiIn
    bool isHardwareMidi (const juce::String& type);    // hwMidiIn, hwMidiOut

    //==========================================================================
    /** Module à plusieurs sorties MIDI : la sortie normale et des sorties en plus,
        reprises par des nodes « prise » invisibles que ShowEngine insère derrière chaque broche. */
    class MultiMidiOutput
    {
    public:
        virtual ~MultiMidiOutput() = default;
        virtual int getNumExtraMidiOutputs() const = 0;
        virtual juce::String getExtraMidiOutputName (int index) const = 0;
        virtual juce::String getMainMidiOutputName() const       { return rc::tr ("Tous"); }
        /** Une sortie en plus peut être masquée dans le rack (appareil MIDI absent) ; ses câbles restent. */
        virtual bool isExtraMidiOutputActive (int) const          { return true; }

        /** Messages de la sortie `index` pour le bloc en cours (rempli par processBlock). */
        virtual const juce::MidiBuffer& getExtraMidiOutput (int index) const = 0;
    };

    /** Node invisible : recopie une sortie en plus d'un module (exécutée après lui dans le bloc). */
    class MidiTapNode : public nodes::BasicNode
    {
    public:
        MidiTapNode (MultiMidiOutput& s, int outputIndex)
            : BasicNode ("Prise MIDI", 0, 0, true, true), source (s), index (outputIndex) {}

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            buffer.clear();
            midi.clear();
            midi.addEvents (source.getExtraMidiOutput (index), 0, -1, 0);
        }

    private:
        MultiMidiOutput& source;
        const int index;
    };

    //==========================================================================
    /** Module à plusieurs entrées MIDI : l'entrée normale et des entrées en plus. Chaque entrée
        en plus est reçue par une node « prise » invisible, exécutée juste avant le module, qui lui
        confie ses messages du bloc. */
    class MultiMidiInput
    {
    public:
        virtual ~MultiMidiInput() = default;
        virtual int getNumExtraMidiInputs() const = 0;
        virtual juce::String getExtraMidiInputName (int index) const = 0;
        virtual juce::String getMainMidiInputName() const        { return "MIDI"; }
        virtual bool isExtraMidiInputActive (int) const           { return true; }

        /** Thread audio, avant le processBlock du module : messages de l'entrée `index`. */
        virtual void receiveExtraMidi (int index, const juce::MidiBuffer&) = 0;
    };

    /** Node invisible : remet au module les messages d'une de ses entrées MIDI en plus. */
    class MidiInputTapNode : public nodes::BasicNode
    {
    public:
        MidiInputTapNode (MultiMidiInput& d, int inputIndex)
            : BasicNode ("Prise MIDI (entrée)", 0, 0, true, true), dest (d), index (inputIndex) {}

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            buffer.clear();
            dest.receiveExtraMidi (index, midi);
            midi.clear();   // la connexion vers le module ne sert qu'à l'ordre d'exécution
        }

    private:
        MultiMidiInput& dest;
        const int index;
    };

    //==========================================================================
    /** Base commune : état sauvegardé (valeurs des paramètres), éditeur générique, snapshots. */
    class ModuleNode : public nodes::BasicNode
    {
    public:
        ModuleNode (ShowGraph&, const juce::String& nodeId, const juce::String& name,
                    int numInputs, int numOutputs, bool midiIn, bool midiOut);

        bool hasEditor() const override                          { return true; }
        juce::AudioProcessorEditor* createEditor() override;

        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void* data, int size) override;

    protected:
        void applySnapshot();

        ShowGraph& graph;

    private:
        nodes::SnapshotTarget snapshot;
    };

    //==========================================================================
    class LevelModule : public ModuleNode
    {
    public:
        LevelModule (ShowGraph&, const juce::String& nodeId, bool stereo);

        void prepareToPlay (double sampleRate, int) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    private:
        juce::AudioParameterFloat* volume = nullptr;
        juce::AudioParameterBool* mute = nullptr;
        juce::SmoothedValue<float> gain { 1.0f };
    };

    //==========================================================================
    /** Console de retours : N entrées -> M sorties (les mix).
        Chaque entrée a un mute et un départ (volume) vers chacune des M sorties ;
        chaque sortie a son volume général et son mute. Éditeur en grille. */
    class MixerModule : public ModuleNode
    {
    public:
        MixerModule (ShowGraph&, const juce::String& nodeId, int inputs, int outputs, bool stereo);

        void prepareToPlay (double sampleRate, int blockSize) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;

        int getNumInputs() const noexcept    { return numInputs; }
        int getNumOutputs() const noexcept   { return numOutputs; }

        juce::AudioParameterFloat& getSend (int input, int output)   { return *sends[(size_t) (input * numOutputs + output)].level; }
        juce::AudioParameterBool&  getInputMute (int input)          { return *inputMutes[(size_t) input]; }
        juce::AudioParameterFloat& getOutputVolume (int output)      { return *masters[(size_t) output].level; }
        juce::AudioParameterBool&  getOutputMute (int output)        { return *masters[(size_t) output].mute; }

        /** Noms des entrées / sorties (donnés dans le rack), pour l'éditeur. Thread de l'interface. */
        void setStripNames (const juce::StringArray& inputNames, const juce::StringArray& outputNames);
        juce::String getInputName (int i) const;
        juce::String getOutputName (int o) const;

    private:
        struct Level
        {
            juce::AudioParameterFloat* level = nullptr;
            juce::AudioParameterBool* mute = nullptr;     // masters seulement
            juce::SmoothedValue<float> gain { 1.0f };
        };

        int numInputs, numOutputs, channelsPerStrip;
        std::vector<Level> sends;                          // [entrée * numOutputs + sortie]
        std::vector<juce::AudioParameterBool*> inputMutes;
        std::vector<Level> masters;
        juce::AudioBuffer<float> mixes;                    // une somme par sortie

        juce::CriticalSection namesLock;
        juce::StringArray inputNames, outputNames;
    };

    //==========================================================================
    /** 1 entrée -> N sorties, un interrupteur par sortie (fondu de 10 ms : pas de clic). */
    class RouterModule : public ModuleNode
    {
    public:
        RouterModule (ShowGraph&, const juce::String& nodeId, int outputs, bool stereo);

        void prepareToPlay (double sampleRate, int blockSize) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    private:
        struct Output
        {
            juce::AudioParameterBool* on = nullptr;
            juce::SmoothedValue<float> gain { 0.0f };
        };

        int numOutputs, channelsPerStrip;
        std::vector<Output> outs;
        juce::AudioBuffer<float> input;
    };

    //==========================================================================
    /** Filtre MIDI : canal, notes, CC, PC (avec plages), pitch bend, aftertouch, autres. */
    class MidiFilterModule : public ModuleNode
    {
    public:
        MidiFilterModule (ShowGraph&, const juce::String& nodeId);

        void prepareToPlay (double, int) override       { filtered.ensureSize (8192); }
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    private:
        bool passes (const juce::MidiMessage&) const;

        juce::AudioParameterInt*  channel = nullptr;
        juce::AudioParameterBool* passNotes = nullptr;
        juce::AudioParameterInt*  noteLow = nullptr;
        juce::AudioParameterInt*  noteHigh = nullptr;
        juce::AudioParameterBool* passCC = nullptr;
        juce::AudioParameterInt*  ccLow = nullptr;
        juce::AudioParameterInt*  ccHigh = nullptr;
        juce::AudioParameterBool* passPC = nullptr;
        juce::AudioParameterInt*  pcLow = nullptr;
        juce::AudioParameterInt*  pcHigh = nullptr;
        juce::AudioParameterBool* passPitchBend = nullptr;
        juce::AudioParameterBool* passAftertouch = nullptr;
        juce::AudioParameterBool* passOther = nullptr;

        juce::MidiBuffer filtered;
    };

    //==========================================================================
    /** Console des entrées / sorties de l'interface audio (node fixe, cachée dans le rack).

        Pour chacun des 32 premiers canaux physiques : gain, mute, solo des entrées ;
        volume, mute des sorties. Ce sont des paramètres ordinaires (MIDI learn, snapshots,
        automation, enregistrés dans le projet). La node ne traite pas d'audio : elle publie
        les gains, que ShowGraph applique directement au tampon du pilote. */
    class ConsoleModule : public ModuleNode
    {
    public:
        static constexpr int numChannels = ShowGraph::Console::maxChannels;

        ConsoleModule (ShowGraph&, const juce::String& nodeId);
        ~ConsoleModule() override;

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        bool hasEditor() const override     { return false; }

        juce::RangedAudioParameter* getInputGain (int channel)    { return inGain[(size_t) channel]; }
        juce::RangedAudioParameter* getInputMute (int channel)    { return inMute[(size_t) channel]; }
        juce::RangedAudioParameter* getInputSolo (int channel)    { return inSolo[(size_t) channel]; }
        juce::RangedAudioParameter* getOutputVolume (int channel) { return outVolume[(size_t) channel]; }
        juce::RangedAudioParameter* getOutputMute (int channel)   { return outMute[(size_t) channel]; }

        /** Identifiants des paramètres d'un canal (pour le MIDI learn, les snapshots). */
        static juce::String inputId (int channel, const char* what)    { return "in" + juce::String (channel) + "_" + what; }
        static juce::String outputId (int channel, const char* what)   { return "out" + juce::String (channel) + "_" + what; }

    private:
        std::array<juce::AudioParameterFloat*, numChannels> inGain {}, outVolume {};
        std::array<juce::AudioParameterBool*, numChannels> inMute {}, inSolo {}, outMute {};
    };

    //==========================================================================
    /** Enregistreur multipiste : un fichier WAV par entrée (mono ou stéréo), et relecture.

        Il enregistre tant que son paramètre « Enregistrer » est actif, indépendamment du
        transport : laissé actif dans le projet, il enregistre dès l'ouverture. ShowEngine gère
        la session : les fichiers de la session s'allongent d'un enregistrement à l'autre,
        jusqu'à « Réinitialiser ».

        Relecture (séances de travail) : les fichiers de la session, chacun avec son volume,
        mélangés sur la sortie mono. Seulement quand le transport du projet est arrêté.

        Entrées MIDI (0 à 16) : chacune devient une piste MIDI de la session (un fichier .mid),
        et a sa sortie MIDI, qui rejoue la piste pendant la relecture. La 1re entrée / sortie
        est la broche MIDI normale, les suivantes sont des broches en plus (-2, -3…). */
    class RecorderModule : public ModuleNode,
                           public MultiMidiOutput,
                           public MultiMidiInput
    {
    public:
        static constexpr int maxInputs = 32, maxMidiInputs = 16;

        RecorderModule (ShowGraph&, const juce::String& nodeId, int numInputs, bool stereo, int numMidiInputs);
        ~RecorderModule() override;

        void prepareToPlay (double, int) override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        int getNumMidiInputs() const noexcept           { return numMidi; }

        // MultiMidiOutput / MultiMidiInput : MIDI 1 = broche normale, MIDI 2… = broches en plus
        int getNumExtraMidiOutputs() const override                     { return juce::jmax (0, numMidi - 1); }
        juce::String getExtraMidiOutputName (int index) const override  { return "MIDI " + juce::String (index + 2); }
        juce::String getMainMidiOutputName() const override             { return numMidi > 1 ? "MIDI 1" : "MIDI"; }
        const juce::MidiBuffer& getExtraMidiOutput (int index) const override
        {
            return replayOut[(size_t) juce::jlimit (1, maxMidiInputs - 1, index + 1)];
        }

        int getNumExtraMidiInputs() const override                      { return juce::jmax (0, numMidi - 1); }
        juce::String getExtraMidiInputName (int index) const override   { return "MIDI " + juce::String (index + 2); }
        juce::String getMainMidiInputName() const override              { return numMidi > 1 ? "MIDI 1" : "MIDI"; }
        void receiveExtraMidi (int index, const juce::MidiBuffer&) override;

        /** Éditeur (fourni par l'interface, qui connaît le show). */
        inline static std::function<juce::AudioProcessorEditor* (RecorderModule&)> editorFactory;
        bool hasEditor() const override                 { return true; }
        juce::AudioProcessorEditor* createEditor() override
        {
            return editorFactory != nullptr ? editorFactory (*this) : ModuleNode::createEditor();
        }

        const juce::String& getNodeId() const noexcept  { return nodeId; }
        int  getNumInputs() const noexcept      { return numInputs; }
        bool isStereo() const noexcept          { return stereo; }
        bool isRecordRequested() const          { return recordParam->get(); }
        juce::AudioParameterBool& getRecordParameter()          { return *recordParam; }
        juce::RangedAudioParameter& getVolumeParameter (int i)  { return *volumes[(size_t) i]; }

        /** Thread de l'interface : les fichiers en cours d'écriture (un par entrée), ou rien.
            recordMidi : les entrées MIDI sont enregistrées, datées à partir de midiStartFrame
            (la fin actuelle de la session). Au retour, le thread audio ne touche plus les anciens. */
        void setTakes (const std::vector<recording::TakeWriter*>&, bool recordMidi = false, juce::int64 midiStartFrame = 0);

        /** Thread de l'interface : messages MIDI enregistrés depuis le dernier appel. */
        void collectMidi (std::vector<recording::MidiEventAt>& destination);

        /** Position de l'enregistrement MIDI (échantillons depuis le début de la session). */
        juce::int64 getMidiRecordPosition() const noexcept   { return midiClock.load(); }

        // --- Relecture (thread de l'interface) ---------------------------------------
        using MidiTrack = std::vector<recording::MidiEventAt>;   // triée par position

        /** Démarre avec ces lecteurs (un par piste audio, nullptr : piste vide) et ces pistes MIDI
            (la piste k sort sur la sortie MIDI k), de longueur length. */
        void startReplay (std::vector<std::unique_ptr<juce::AudioFormatReader>>&& readers,
                          std::vector<MidiTrack>&& midiTracks, juce::int64 length);
        void stopReplay();
        bool isReplaying() const noexcept                { return replaying.load(); }
        void setReplayPosition (juce::int64 sample)      { replayPosition = juce::jmax ((juce::int64) 0, sample); }
        juce::int64 getReplayPosition() const noexcept   { return replayPosition.load(); }

    private:
        void recordMidiInput (int track, const juce::MidiBuffer&);
        void replayMidi (juce::int64 position, int count, juce::MidiBuffer& mainOut);
        void releaseReplayNotes (juce::MidiBuffer& mainOut);
        juce::MidiBuffer& replayOutput (int track, juce::MidiBuffer& mainOut);

        const juce::String nodeId;
        const int numInputs;
        const bool stereo;
        const int numMidi;
        juce::AudioParameterBool* recordParam = nullptr;
        std::array<juce::AudioParameterFloat*, maxInputs> volumes {};

        juce::SpinLock takeLock;
        std::array<recording::TakeWriter*, maxInputs> takes {};
        juce::AudioBuffer<float> pair;   // une entrée stéréo, à part ; lecture d'un fichier

        // Enregistrement MIDI : file sans verrou, audio -> interface
        bool midiRecording = false;                        // sous takeLock
        std::atomic<juce::int64> midiClock { 0 };
        static constexpr int midiCapacity = 16384;
        juce::AbstractFifo midiFifo { midiCapacity };
        std::vector<recording::MidiEventAt> midiEvents;
        std::array<juce::MidiBuffer, maxMidiInputs> extraIn;   // entrées en plus, pour le bloc en cours

        juce::SpinLock replayLock;
        std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;   // remplacés sous verrou
        std::vector<MidiTrack> replayTracks;                              // idem
        std::atomic<bool> replaying { false };
        std::atomic<juce::int64> replayPosition { 0 };
        juce::int64 replayLength = 0;
        float appliedGain[maxInputs] {};

        // Relecture MIDI (thread audio)
        std::array<juce::MidiBuffer, maxMidiInputs> replayOut;   // [0] inutilisé : la sortie normale est le tampon du bloc
        std::array<size_t, maxMidiInputs> replayCursor {};
        juce::int64 expectedPosition = -1;
        bool midiWasReplaying = false;
        std::array<std::array<juce::uint16, 128>, maxMidiInputs> heldNotes {};   // bits : canaux 1-16
    };

    //==========================================================================
    /** Macro : détecte ses déclencheurs (entrée MIDI, paramètre « Déclencher ») sur le thread
        audio ; ShowEngine exécute ses actions (rangées dans le modèle) sur le thread de
        l'interface. Sortie MIDI : les messages des actions « Envoyer MIDI ». */
    class MacroModule : public ModuleNode
    {
    public:
        enum class MidiTrigger { none = 0, note, cc, pc };

        MacroModule (ShowGraph&, const juce::String& nodeId);

        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        /** Éditeur (fourni par l'interface, qui connaît le show). */
        inline static std::function<juce::AudioProcessorEditor* (MacroModule&)> editorFactory;
        bool hasEditor() const override                 { return true; }
        juce::AudioProcessorEditor* createEditor() override
        {
            return editorFactory != nullptr ? editorFactory (*this) : ModuleNode::createEditor();
        }

        const juce::String& getNodeId() const noexcept  { return nodeId; }

        /** Thread de l'interface : déclencheur MIDI (d'après le modèle). */
        void setMidiTrigger (MidiTrigger, int number, int channel);

        /** Thread de l'interface : nombre de déclenchements depuis le dernier appel. */
        int takeTriggers()                              { return triggers.exchange (0); }

        /** Thread de l'interface : message à envoyer sur la sortie MIDI. */
        void sendMidi (const juce::MidiMessage&);

    private:
        const juce::String nodeId;
        juce::AudioParameterBool* triggerParam = nullptr;
        bool lastTriggerValue = false;
        juce::uint8 lastCC = 0;

        std::atomic<int> triggerType { 0 }, triggerNumber { 0 }, triggerChannel { 0 };
        std::atomic<int> triggers { 0 };

        struct Outgoing { juce::uint8 bytes[3]; int size; };
        static constexpr int capacity = 256;
        juce::AbstractFifo fifo { capacity };
        Outgoing outgoing[capacity];
    };
}
