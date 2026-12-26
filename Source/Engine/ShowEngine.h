#pragma once

#include "../Model/Show.h"
#include "AudioEngine.h"
#include "Playback.h"
#include "Recording.h"
#include <map>
#include <set>

namespace rc::modules { class RecorderModule; class SampleLauncherModule; struct SampleAudio; }

/**
    Fait vivre un Show dans le moteur audio.

      - À chaque modification du modèle (regroupées en asynchrone), le show est
        « compilé » en données immuables (playback::CompiledShow) et publié dans
        le graphe. L'ancienne version est libérée quelques secondes plus tard.
      - Le graphe est construit d'après le rack du modèle : entrées/sorties
        hardware, nodes des pistes et du clic, plugins, connexions. Les plugins
        sont chargés une seule fois, puis conservés tant que leur node existe.
      - Transport et navigation : commandes envoyées au graphe ; la position
        affichée est relue ~30 fois par seconde.

    Les ChangeListeners sont notifiés (de façon synchrone) quand le show est
    remplacé (nouveau, ouverture) et quand il est enregistré.
*/
class ShowEngine : public juce::ChangeBroadcaster,
                   private juce::ValueTree::Listener,
                   private juce::ChangeListener,
                   private juce::AsyncUpdater,
                   private juce::Timer
{
public:
    ShowEngine (AudioEngine&, juce::File workingDirectory);
    ~ShowEngine() override;

    // --- Fichiers -------------------------------------------------------------
    void newShow (bool withDemoContent);
    bool loadShow (const juce::File&);
    bool saveShow (const juce::File&);

    /** Copie dans « <projet> - Médias » les fichiers audio utilisés hors du dossier du
        projet (événements, sons du clic), et y fait pointer le projet (annulable).
        Le projet doit avoir été enregistré. Renvoie un compte rendu à afficher. */
    juce::String collectMedia();
    juce::File getShowFile() const              { return showFile; }

    rc::Show& getShow()                         { return *show; }

    // --- Transport ------------------------------------------------------------
    /** Origine d'une commande. Deux appuis ne forment un « double appui » (sortie de boucle
        immédiate) que s'ils viennent de la même source. */
    enum class Source { interface, keyboard, midi };

    void play();
    /** Arrêt. Dans une boucle à sortie « terminer la boucle » : arrêt à la fin du tour,
        ou tout de suite au deuxième appui en moins de deux secondes. */
    void stop (Source = Source::interface);
    void togglePlay (Source = Source::interface);
    bool isPlaying() const;

    /** Arrêt et coupure de tout : notes (plugins, pistes MIDI, sortie MIDI), queues des plugins. */
    void panic();

    void setClickEnabled (bool);
    bool isClickEnabled() const;

    // --- Navigation -----------------------------------------------------------
    // Boucles à sortie « terminer la boucle » (pendant la lecture) :
    //   - partie en boucle : « partie suivante » sort à la fin du tour (deux appuis : tout de
    //     suite) ; « chanson suivante » passe tout de suite à la chanson suivante ;
    //   - chanson en boucle : « chanson suivante » sort à la fin du tour (deux appuis : tout de suite).
    // Les commandes « précédente » ignorent les boucles.
    void goToSetlistEntry (int entryIndex);
    void nextSong (Source = Source::interface);
    void previousSong();

    void goToPart (int partIndex);              // partie de la chanson courante
    void nextPart (Source = Source::interface);
    void previousPart();

    /** Entrée de la setlist active en cours, ou -1 si l'on écoute une chanson hors setlist. */
    int  getCurrentSetlistEntry() const;

    /** Chanson affichée par la timeline : celle choisie dans l'onglet Show, et sinon
        celle qui joue. Elle suit automatiquement le transport quand il change de chanson. */
    void     setFocusedSong (const rc::Song&);
    rc::Song getFocusedSong() const;

    /** Place la tête de lecture dans une chanson (devient la chanson courante). */
    void setPositionInSong (const rc::Song&, double beatInSong);

    // --- Fichiers audio -------------------------------------------------------
    juce::AudioFormatManager& getFormatManager()   { return formatManager; }
    bool   canReadAudioFile (const juce::File&);
    double getAudioFileLength (const juce::File&);          // secondes, 0 si illisible
    float  getPeakLevel (const juce::File&, double startSeconds, double lengthSeconds);

    // --- État de lecture, mis à jour ~30 fois par seconde ---------------------
    struct PlayheadInfo
    {
        bool isPlaying = false;
        bool betweenSongs = true;   // vrai seulement si aucune chanson n'est jouable
        int  setlistEntry = -1;     // -1 : écoute d'une chanson hors setlist
        int  setlistSize = 0;
        juce::String songName, partName;
        int  partIndex = -1;
        int  bar = 0;               // à partir de 0
        double beat = 0.0;          // pulsation dans la mesure, à partir de 0
        double tempo = 120.0;
        int  numerator = 4, denominator = 4;
        int  songIndex = -1;        // chanson courante (indice dans le show)
        double beatInSong = 0.0;    // position dans cette chanson, en temps
        bool inPartLoop = false, inSongLoop = false;   // la lecture est dans une boucle
        int  loopPending = 0;       // transport::pendingExit / pendingStop : sortie en fin de tour
        juce::String loopStatus;    // texte à afficher (vide hors boucle)
    };

    PlayheadInfo getPlayheadInfo() const        { return playhead; }

    // --- Rack -----------------------------------------------------------------
    AudioEngine& getAudioEngine()               { return audio; }

    /** Broches d'une node du rack, telles que le moteur les voit. */
    struct PinInfo
    {
        int numInputs = 0, numOutputs = 0;
        bool midiIn = false, midiOut = false;
        juce::StringArray inputNames, outputNames;
        juce::StringArray inputKeys, outputKeys;   // clé de renommage par broche (vide : non renommable)
        juce::StringArray extraMidiOutputs;        // sorties MIDI en plus (nom de chacune)
        juce::StringArray extraMidiInputs;         // entrées MIDI en plus (nom de chacune)
        std::vector<int> extraMidiOutputChannels, extraMidiInputChannels;   // canal de chacune (-2, -3…)
        juce::String midiInName { "MIDI" }, midiOutName { "MIDI" };   // broches MIDI normales
        bool missing = false;           // plugin introuvable ou impossible à charger
        bool inactive = false;          // plugin éteint en ce moment (activité par chanson)
        bool forcedStop = false;        // arrêt forcé : déchargé, signal direct
        juce::String error;
    };

    PinInfo getPinInfo (const rc::RackNode&);

    /** Processeur d'une node (enveloppe de plugin ou node interne), nullptr s'il n'existe pas. */
    juce::AudioProcessor* getProcessor (const juce::String& nodeId);

    /** Le plugin hébergé par une node plugin (pour son éditeur), nullptr sinon. */
    juce::AudioPluginInstance* getPluginInstance (const juce::String& nodeId);

    /** Recopie l'état du plugin dans le modèle (avant suppression, avant enregistrement). */
    void capturePluginState (const juce::String& nodeId);

    /** Activité des sorties d'une node (câbles animés du rack) ; nullptr si elle n'est pas mesurée. */
    rc::metering::OutputMeter* getOutputMeter (const juce::String& nodeId);

    // --- Paramètres (MIDI learn, et bientôt snapshots et automation) ------------
    /** Paramètres d'une node : bypass puis paramètres du plugin, ou ceux d'une node interne. */
    juce::Array<juce::AudioProcessorParameter*> getParameters (const juce::String& nodeId);
    juce::AudioProcessorParameter* findParameter (const juce::String& nodeId, const juce::String& paramId);

    /** Nom affiché d'un paramètre (« Bypass (plugin) » pour le bypass propre au plugin). */
    juce::String getParameterDisplayName (const juce::String& nodeId, juce::AudioProcessorParameter&);

    /** Identifiant stable d'un paramètre (celui du plugin pour un VST3 / AU). */
    static juce::String getParameterId (juce::AudioProcessorParameter&);

    /** Dernier paramètre manipulé dans l'interface d'un plugin, nullptr sinon. */
    juce::AudioProcessorParameter* getLastTouchedParameter (const juce::String& nodeId);

    MidiControl& getMidiControl()               { return audio.getMidiControl(); }

    /** Sortie actuelle d'un LFO (0..1), pour l'affichage. */
    float getLfoValue (int index) const         { return audio.getGraph().getLfoValue (index); }

    // --- Snapshots ----------------------------------------------------------------
    /** Mémorise dans le snapshot la valeur actuelle de tous les paramètres du rack. */
    void captureSnapshot (const rc::Snapshot&);

    /** Rappel immédiat (appliqué par le moteur audio au bloc suivant). */
    void recallSnapshot (int index)             { audio.getGraph().snapshotRequest = index; }

    /** Dernier snapshot rappelé, -1 si aucun. */
    int getCurrentSnapshot() const              { return audio.getGraph().getCurrentSnapshot(); }

    // --- Enregistrement ------------------------------------------------------------
    /** Mode enregistrement : pendant la lecture, les pistes armées de la chanson en cours
        enregistrent (audio : un fichier par prise ; MIDI : un clip par prise). */
    void setRecordEnabled (bool);
    bool isRecordEnabled() const                { return recordEnabled; }

    /** Une prise reçoit-elle des données (pistes ou enregistreur multipiste) ? */
    bool isRecording() const;

    /** Prises en cours, pour la timeline. */
    struct RecordingInfo { juce::String trackId; double startBeat = 0.0; };
    std::vector<RecordingInfo> getActiveRecordings();

    /** Dossier des enregistrements : à côté du projet, sinon dans Documents/Raclette. */
    juce::File getRecordingFolder() const;

    // --- Enregistreur multipiste (module) ----------------------------------------------
    struct RecorderStatus
    {
        bool hasSession = false, recording = false, replaying = false;
        bool loaded = false;             // ancien enregistrement chargé pour être relu
        double sampleRate = 48000.0, lengthSeconds = 0.0, positionSeconds = 0.0;
        juce::File folder;
        std::vector<juce::File> files;   // pistes audio puis pistes MIDI (.mid)
        juce::StringArray names;
        std::vector<double> seconds;     // longueur de chaque piste
        int numAudioTracks = 0;          // les suivantes sont des pistes MIDI
        std::vector<std::vector<double>> midiNotes;   // par piste MIDI : début des notes (secondes)
    };

    RecorderStatus getRecorderStatus (const juce::String& nodeId);

    /** Relecture de la session : refusée si le projet joue ou si l'enregistrement tourne. */
    bool setRecorderReplay (const juce::String& nodeId, bool play);
    void seekRecorder (const juce::String& nodeId, double seconds);

    /** « Fermer l'enregistrement » : arrête l'enregistrement et termine la session. Les fichiers
        restent sur le disque ; si folderName est donné, le dossier enregistré prend ce nom
        (doublon : _002, _003…). Le prochain enregistrement crée de nouveaux fichiers. */
    void closeRecorder (const juce::String& nodeId, const juce::String& folderName);

    /** Dossiers de sessions enregistrées (les plus récents d'abord). */
    juce::Array<juce::File> getRecorderFolders() const;

    /** Charge un ancien enregistrement pour le relire (refusé pendant un enregistrement). */
    bool loadRecorderFolder (const juce::String& nodeId, const juce::File& folder);

    // --- Sample launcher --------------------------------------------------------------
    /** Dossier des samples : « <show> - Samples » à côté du show, sinon celui des préférences. */
    juce::File getSamplesFolder() const;

    /** Copie un fichier dans le dossier des samples et renvoie la copie à utiliser.
        Même nom déjà présent : même contenu (somme de contrôle) -> ce fichier, sans doublon ;
        sinon une copie « nom_002 », « nom_003 »… Vide si la copie est impossible. */
    juce::File importSample (const juce::File& source);

    // --- Médias de la timeline ----------------------------------------------------------
    /** « <show> - Médias », à côté du fichier show (vide si le show n'a pas de fichier). */
    static juce::File getMediaFolder (const juce::File& showFile);

    /** Fichier audio déposé dans la timeline : copié dans le dossier des médias (sans doublon,
        comme les samples) ; renvoie le fichier à utiliser. Show jamais enregistré : l'original,
        copié au premier enregistrement. */
    juce::File importMedia (const juce::File& source);

    /** Fichier audio lisible (WAV, MP3, AIFF, FLAC…) ? */
    bool isAudioFile (const juce::File&);

    /** Sample déjà décodé pour un Sample launcher (forme d'onde de l'éditeur), nullptr sinon. */
    std::shared_ptr<const rc::modules::SampleAudio> getDecodedSample (const juce::File&) const;

    // --- Macros ---------------------------------------------------------------------
    /** Exécute la macro (module Macro) maintenant. */
    void runMacro (const juce::String& nodeId, Source = Source::interface);

    /** Une touche a été pressée : lance les macros qui y répondent. Vrai si au moins une. */
    bool triggerMacrosForKey (const juce::KeyPress&);

    // --- Pistes MIDI ----------------------------------------------------------------
    /** Joue tout de suite un message sur la sortie d'une piste MIDI (aperçu de l'éditeur). */
    void sendMidiPreview (const juce::String& trackId, const juce::MidiMessage&);

    /** Appelé juste avant qu'une node soit retirée du graphe (pour fermer la fenêtre de son plugin). */
    std::function<void (const juce::String& nodeId)> onNodeRemoved;

    /** Autres vues à prévenir avant le retrait d'une node (clé : la vue, pour se désinscrire). */
    void addNodeRemovedCallback (void* owner, std::function<void (const juce::String& nodeId)> callback)
                                                    { nodeRemovedCallbacks[owner] = std::move (callback); }
    void removeNodeRemovedCallback (void* owner)    { nodeRemovedCallbacks.erase (owner); }

private:
    /** Copie sans doublon (voir importSample) ; vide si impossible. */
    static juce::File copyIntoFolder (const juce::File& source, const juce::File& folder);

    /** Chemins des médias (clips audio, samples, sons du clic) : relatifs au dossier du show
        dans le fichier (portables PC <-> Mac), absolus en mémoire. */
    static void makeMediaPathsRelative (juce::ValueTree tree, const juce::File& showFolder);
    static void resolveMediaPaths (juce::ValueTree tree, const juce::File& showFile);

    /** Avant d'enregistrer : copie dans « <show> - Médias » l'audio de la timeline qui est hors
        du dossier du show (import avant le premier enregistrement, « Enregistrer sous » ailleurs). */
    void copyTimelineMediaFor (const juce::File& newShowFile);

    void attach (std::unique_ptr<rc::Show>, const juce::File&);
    void compile();
    void syncRack();
    void syncMidiPorts();                           // appareils MIDI -> ports du show et du graphe
    std::unique_ptr<juce::AudioProcessor> createProcessor (const rc::RackNode&);
    /** Module hardware : indice de chaque port monté (canal actif de l'interface ou port MIDI du
        show), -1 s'il est absent. */
    std::vector<int> resolveHardwarePorts (const rc::RackNode&);
    void removeGraphNode (const juce::String& nodeId);
    void syncNodeParameters();                      // modèle -> paramètres des nodes
    void pullParametersToModel();                   // paramètres modifiés en MIDI -> modèle
    void rebuildMidiMappings (const std::set<juce::String>* onlyNodes = nullptr, const juce::String* exceptNode = nullptr);
    void releaseRetired (bool all);
    void updatePlayheadInfo();

    int      currentEntryIndex() const;     // indice brut du transport (setlist + prévisualisations)
    rc::Song currentSong() const;
    double   currentSeconds() const;
    int      currentPartIndex() const;

    // Boucles : celle où se trouve la lecture, et double appui (même commande, même source, < 2 s)
    struct LoopContext { bool active = false, finish = false; int part = -1; };   // part -1 : chanson
    LoopContext currentLoop() const;
    enum class LoopCommand { none, stop, nextSong, nextPart };
    struct LoopTap { LoopCommand command = LoopCommand::none; Source source = Source::interface; juce::uint32 time = 0; };
    LoopTap lastLoopTap;
    bool isSecondTap (LoopCommand, Source, int expectedPending);

    void compileAutomation (rc::playback::CompiledShow&);

    // Enregistrement
    struct TrackTake
    {
        juce::String trackId, songId;
        std::unique_ptr<rc::recording::TakeWriter> audio;
        std::unique_ptr<rc::recording::MidiTake> midi;

        const rc::recording::TakePosition& position() const   { return audio != nullptr ? audio->position : midi->position; }
    };

    /** Session d'un enregistreur multipiste : ses fichiers, qui s'allongent d'un
        enregistrement à l'autre jusqu'à « Réinitialiser ». */
    struct RecorderSession
    {
        juce::File folder;
        std::vector<juce::File> files;                                       // un par entrée
        juce::StringArray names;
        std::vector<juce::int64> frames;                                     // longueur écrite (à l'arrêt)
        std::vector<std::unique_ptr<rc::recording::TakeWriter>> writers;     // pendant l'enregistrement
        double sampleRate = 48000.0;
        int channels = 1;
        bool recording = false;
        bool loaded = false;    // ancien enregistrement chargé : relu, jamais écrit

        // Pistes MIDI (une par entrée MIDI) : messages datés depuis le début de la session
        std::vector<juce::File> midiFiles;
        juce::StringArray midiNames;
        std::vector<std::vector<rc::recording::MidiEventAt>> midiEvents;
        juce::int64 midiFrames = 0;   // longueur des pistes MIDI (à l'arrêt)

        juce::int64 getLength() const
        {
            auto length = midiFrames;
            for (auto f : frames)
                length = juce::jmax (length, f);
            return length;
        }
    };

    juce::File uniqueRecordingFolder (const juce::String& wantedName) const;
    void pauseRecorderSession (RecorderSession&, rc::modules::RecorderModule&);
    void collectRecorderMidi (RecorderSession&, rc::modules::RecorderModule&);
    static void writeMidiFile (const juce::File&, const std::vector<rc::recording::MidiEventAt>&, juce::int64 lengthFrames, double sampleRate);
    static bool readMidiFile (const juce::File&, double sampleRate, std::vector<rc::recording::MidiEventAt>&, juce::int64& lengthFrames);
    juce::StringArray recorderTrackNames (const rc::RackNode&, int numInputs) const;

    // Sample launcher : samples décodés, partagés (clé : chemin du fichier)
    void syncSampleLauncher (const rc::RackNode&, rc::modules::SampleLauncherModule&);
    std::map<juce::String, std::shared_ptr<const rc::modules::SampleAudio>> decodedSamples;

    void manageRecording();
    void prepareTakes();
    void finishTakes (bool commitToShow);
    void detachTake (TrackTake&);
    void commitAudioTake (TrackTake&);
    void commitMidiTake (TrackTake&);
    void manageRecorderModules();
    void manageMacros();
    void stopRecorderSession (const juce::String& nodeId);
    void stopAllRecording (bool commitToShow);
    juce::File makeTakeFile (const juce::String& songName, const juce::String& trackName) const;

    void updateConsoleChannelMap();   // canaux activés de l'interface -> console
    void compileMidiClips (const rc::Song&, rc::playback::CompiledSong&, const rc::playback::CompiledShow&,
                           const std::map<juce::String, int>& trackIndexById);
    std::shared_ptr<rc::playback::EventStream> getStream (const rc::AudioEvent&, const std::vector<double>& jumpPoints);
    std::shared_ptr<const rc::playback::ClickSample> getClickSample (const juce::String& path, bool accent);

    // ValueTree::Listener : une modification du rack ne resynchronise que le graphe ;
    // toute autre modification recompile le show (ce qui resynchronise aussi le graphe).
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override         { nodeListChanged (child); modelChanged (parent); }
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override  { nodeListChanged (child); modelChanged (parent); }
    void nodeListChanged (const juce::ValueTree& child);   // une node ajoutée / retirée peut porter une activité
    void valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) override             { modelChanged (parent); }
    void modelChanged (const juce::ValueTree& where);

    void handleAsyncUpdate() override;
    bool needsCompile = false, needsRackSync = false, needsParamSync = false, needsLfoSync = false;
    bool snapshotsDirty = true;     // tables de snapshots à reconstruire à la prochaine compilation
    bool compiling = false;
    std::shared_ptr<const std::vector<rc::playback::CompiledShow::SnapshotNode>> snapshotTables;
    void buildSnapshotTables();
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // périphérique audio modifié
    void timerCallback() override;

    AudioEngine& audio;
    juce::File workingDir;
    juce::AudioFormatManager formatManager;

    std::unique_ptr<rc::Show> show;
    juce::File showFile;

    // Show compilé en service, et anciennes versions en attente de libération
    std::shared_ptr<rc::playback::CompiledShow> compiled;
    struct Retired { std::shared_ptr<rc::playback::CompiledShow> show; juce::uint32 time; };
    std::vector<Retired> retired;

    // Lecteurs réutilisés d'une compilation à l'autre (clé : événement + fichier + offset)
    std::map<juce::String, std::shared_ptr<rc::playback::EventStream>> streams;
    std::set<juce::String> usedStreamKeys;      // clés utilisées par la compilation en cours
    std::map<juce::String, std::shared_ptr<const rc::playback::ClickSample>> clickSamples;

    // Graphe : identifiant de node du rack -> node du graphe
    using NodeID = juce::AudioProcessorGraph::NodeID;
    std::map<juce::String, NodeID> graphNodes;
    std::map<juce::String, NodeID> tapNodes;                  // « node#sortie » -> prise MIDI invisible
    void removeTapsOf (const juce::String& nodeId);
    std::map<juce::String, juce::String> graphSignatures;   // configuration d'un module à sa création
    std::map<juce::String, juce::String> nodeErrors;   // plugins impossibles à charger

    PlayheadInfo playhead;

    juce::TimeSliceThread recordThread { "Raclette enregistrement" };
    bool recordEnabled = false;
    std::vector<std::unique_ptr<TrackTake>> takes;
    juce::String takesSignature;
    std::map<juce::String, std::unique_ptr<RecorderSession>> recorderSessions;
    std::map<void*, std::function<void (const juce::String&)>> nodeRemovedCallbacks;

    juce::String focusedSongId, lastTransportSongId;
    juce::String lastActiveSetlistId;
    juce::StringArray lastEntrySongIds;           // chanson de chaque entrée à la compilation précédente

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShowEngine)
};
