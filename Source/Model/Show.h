#pragma once

/*
    Modèle de données du show, stocké dans un juce::ValueTree :
      - annuler / rétablir gratuit (UndoManager),
      - notifications automatiques à l'interface et au moteur,
      - sérialisation XML directe.

    SHOW name
      SONGS                    la bibliothèque : toutes les chansons du projet
        SONG id name tempo numerator denominator lengthBars endAction [loopExit] [snapshot]
             loopExit : sortie de la boucle de chanson (endAction = boucle), voir LoopExit
          TRACKS               pistes de la chanson (chaque chanson a les siennes)
            TRACK id name volumeDb mute solo [kind midiChannel] [armed monitor]
                  armed : prête à enregistrer ; monitor : l'entrée est écoutée (audio)
                  kind : absent = piste audio, « midi » = piste MIDI (canal de sortie midiChannel, 1-16)
                  (les projets d'avant, aux pistes communes, sont convertis à l'ouverture)
          PARTS
            PART id name bar [tempo tempoRamp] [numerator denominator] [snapshot] [loop loopExit]
                 loop : la partie boucle sur elle-même ; loopExit : sortie de cette boucle
                 bar : mesure de début, à partir de 0
                 tempo, numerator/denominator : facultatifs ; absents, la partie
                 hérite du tempo / de la signature de la partie précédente
                 tempoRamp : le tempo évolue progressivement jusqu'au changement suivant
          CONTROLS             piste de contrôle : événements posés librement sur la timeline
            CONTROL id kind bar [beatInBar] [tempo tempoRamp | numerator denominator | snapshot]
                 kind : tempo, timesig, snapshot. Position en mesure (+ temps dans la mesure,
                 en noires) : les événements restent sur leur mesure si les signatures changent.
                 Une signature tombe toujours en début de mesure.
                 À position égale : piste de contrôle > partie > réglages de la chanson.
          EVENTS               événements audio de la chanson
            EVENT id trackId file name startBeat offset length gainDb fadeIn fadeOut
                 startBeat : position en temps (beats) depuis le début de la chanson
                 offset, length, fadeIn, fadeOut : en secondes (l'audio n'est pas
                 étiré : il reste calé sur sa mesure si le tempo change)
          MIDICLIPS            clips des pistes MIDI
            CLIP id trackId name startBeat lengthBeats midiData
                 startBeat, lengthBeats : en temps (le MIDI suit le tempo)
                 midiData : une ligne par élément, positions en temps depuis le début du clip
                   « n début durée note vélocité »     note
                   « c début contrôleur valeur »      CC 0-127 (64 = sustain), -1 = Program Change
          AUTOMATION           courbes d'automation de la chanson
            LANE id nodeId paramId enabled points
                 n'importe quel paramètre d'une node du rack (identifiant stable du paramètre)
                 points : une ligne « temps valeur » par point, valeur normalisée 0..1,
                 interpolation linéaire ; avant le premier / après le dernier : valeur tenue
          TIME_SIGS            changements de signature libres (non exposés pour l'instant)
          TEMPOS               changements de tempo libres (non exposés pour l'instant)
      SETLISTS activeSetlist   les setlists ; une seule est active (jouée)
        SETLIST id name        ordre de jeu : des références vers les chansons
          ENTRY songId         (une chanson peut figurer dans plusieurs setlists)
      CLICK enabled audioEnabled volumeDb accentFile beatFile
            midiEnabled midiChannel accentNote beatNote accentVelocity beatVelocity
      LFOS                     oscillateurs basse fréquence, affectés à des paramètres du rack
        LFO id name shape amplitude lfoOffset sync hz cycleBeats phase
            shape : 0 sinus, 1 carré, 2 triangle ; amplitude, lfoOffset : 0..1 ;
            sync : fréquence en temps (cycleBeats noires par cycle, phase calée sur la chanson)
            sinon en Hz ; phase : décalage, 0..1 (un tour)
          TARGET nodeId paramId min max    paramètre piloté, dans sa plage (normalisée)
      SNAPSHOTS pcEnabled pcChannel pcDevice     scènes : valeurs des paramètres du rack
        SNAPSHOT id name                         rappel par Program Change (PC 0 = 1er snapshot)
          NODEVALUES nodeId values               values : « paramId<TAB>valeur » par ligne
      RACK                     le graphe de nodes (global au projet)
        NODES
          NODE id type name x y [trackId]
               [plugin pluginState bypassed alwaysActive activeSongs numIns numOuts midiIn midiOut]
               alwaysActive / activeSongs : activité par chanson (identifiants séparés par des virgules)
               snapshotExcluded : node entière ignorée par les snapshots
               snapshotParams : paramètres rappelés par les snapshots (opt-in : aucun par défaut)
               [moduleType modInputs modOutputs stereo] [inputNames outputNames]
               [colour]      couleur choisie (ARGB hexadécimal) ; absente : couleur par défaut du type
               [forcedStop]  arrêt forcé : node déchargée, signal direct ; jamais automatisable,
                             réactivée seulement à la main (non annulable)
               Macro : [keyTrigger midiTrigger triggerNumber triggerChannel]
               Enregistreur : [recorderName]   nom du dossier des prochaines sessions
                              [modMidiInputs]  nombre d'entrées MIDI (autant de sorties MIDI)
               Modules hardware : [hwPorts]   ports montés, un par ligne (doublons permis)
               Sample launcher : [padLabel]    texte de la touche (vide : la note)
                 SAMPLE id file velocityLow velocityHigh gainDb [sampleOffset] [envelope]   un sample, sa plage de vélocité
                 ACTION kind a b c d     action exécutée dans l'ordre (voir Engine/Macros.h)
               inputNames / outputNames : lignes « clé<TAB>nom ». Clé = numéro d'entrée / sortie
               pour un module, nom du canal physique pour les entrées / sorties de l'interface
               type : audioIn, audioOut, midiIn, midiOut, click, track, plugin, module, console
               (les nodes fixes et celles des pistes sont gérées automatiquement)
        CONNECTIONS
          CONNECTION sourceNode sourceChannel destNode destChannel   (canal -1 = MIDI)
        MAPPINGS               assignations MIDI (MIDI learn), une par paramètre
          MAPPING nodeId paramId device channel cc min max toggle
               device : nom du port MIDI, vide = tous ; channel : 0 = tous, sinon 1-16
               min / max : plage normalisée (0..1) ; toggle : un appui inverse la valeur

    CE MODÈLE EST LA SOURCE DE VÉRITÉ. ShowEngine le « compile » en données
    immuables lues par le moteur audio, à chaque modification. Une seule pile
    d'annulation (celle du show) couvre donc tout.

    Les classes Track, AudioEvent, Song et Part sont de simples poignées vers un
    nœud de l'arbre : légères à copier, mais à ne pas conserver longtemps.
*/

#include <juce_data_structures/juce_data_structures.h>
#include <juce_graphics/juce_graphics.h>
#include "Identifiers.h"
#include "MusicalTime.h"
#include <map>

namespace rc
{
    enum class EndAction
    {
        stop     = 0,   // arrêt à la fin de la chanson
        nextSong = 1,   // enchaîne sur l'entrée suivante de la setlist
        loop     = 2    // boucle sur la chanson
    };

    /** Sortie d'une boucle (chanson ou partie). */
    enum class LoopExit
    {
        immediate = 0,  // partie / chanson suivante, arrêt : tout de suite
        finish    = 1   // à la fin du tour en cours (deux appuis en moins de 2 s : tout de suite)
    };

    //==========================================================================
    class Part
    {
    public:
        Part() = default;
        Part (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getName() const      { return state[ids::name]; }
        void setName (const juce::String& newName);

        int  getBar() const               { return state[ids::bar]; }
        void setBar (int newBar);         // retrie les parties de la chanson

        // Tempo et signature propres à la partie (facultatifs)
        bool   hasTempo() const           { return state.hasProperty (ids::tempo); }
        double getTempo() const           { return state.getProperty (ids::tempo, 120.0); }
        void   setTempo (double bpm);
        void   clearTempo();

        bool hasTempoRamp() const         { return state[ids::tempoRamp]; }
        void setTempoRamp (bool);

        bool hasTimeSig() const           { return state.hasProperty (ids::numerator); }
        int  getNumerator() const         { return state.getProperty (ids::numerator, 4); }
        int  getDenominator() const       { return state.getProperty (ids::denominator, 4); }
        void setTimeSig (int numerator, int denominator);
        void clearTimeSig();

        /** Snapshot rappelé au début de la partie (vide : aucun). */
        juce::String getSnapshotId() const  { return state[ids::snapshot]; }
        void setSnapshotId (const juce::String&);

        /** La partie boucle sur elle-même, jusqu'à une sortie de boucle. */
        bool isLoop() const               { return state[ids::partLoop]; }
        void setLoop (bool);

        LoopExit getLoopExit() const      { return (int) state[ids::loopExit] == 1 ? LoopExit::finish : LoopExit::immediate; }
        void     setLoopExit (LoopExit);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    class Track
    {
    public:
        Track() = default;
        Track (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getName() const      { return state[ids::name]; }
        void setName (const juce::String&);

        double getVolumeDb() const        { return state.getProperty (ids::volumeDb, 0.0); }
        void   setVolumeDb (double);

        bool isMuted() const              { return state[ids::mute]; }
        void setMuted (bool);

        bool isSolo() const               { return state[ids::solo]; }
        void setSolo (bool);

        /** Armée pour l'enregistrement (commande de jeu : non annulable). */
        bool isArmed() const              { return state[ids::armed]; }
        void setArmed (bool);

        /** Écoute de l'entrée (piste audio) : ce qui arrive sur ses broches d'entrée est entendu. */
        bool isMonitoring() const         { return state[ids::monitor]; }
        void setMonitoring (bool);

        /** Piste MIDI (sinon audio). Fixé à la création. */
        bool isMidi() const               { return state[ids::kind].toString() == "midi"; }
        int  getMidiChannel() const       { return state.getProperty (ids::midiChannel, 1); }
        void setMidiChannel (int);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    /** Événement audio : une portion d'un fichier posée sur une piste. */
    class AudioEvent
    {
    public:
        AudioEvent() = default;
        AudioEvent (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getTrackId() const   { return state[ids::trackId]; }
        void setTrackId (const juce::String&);

        juce::File   getFile() const      { return juce::File (state[ids::file].toString()); }
        juce::String getName() const      { return state[ids::name]; }

        double getStartBeat() const       { return state[ids::startBeat]; }
        void   setStartBeat (double);

        double getOffset() const          { return state[ids::offset]; }     // secondes dans le fichier
        void   setOffset (double);

        double getLength() const          { return state[ids::length]; }     // secondes
        void   setLength (double);

        double getGainDb() const          { return state[ids::gainDb]; }
        void   setGainDb (double);

        double getFadeIn() const          { return state[ids::fadeIn]; }     // secondes
        void   setFadeIn (double);

        double getFadeOut() const         { return state[ids::fadeOut]; }    // secondes
        void   setFadeOut (double);

        static constexpr double minLength = 0.01;

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    /** Réglages du clic (communs au show). */
    class ClickSettings
    {
    public:
        ClickSettings (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isEnabled() const            { return state.getProperty (ids::enabled, false); }
        void setEnabled (bool);           // non annulable : c'est une commande de jeu

        bool isAudioEnabled() const       { return state.getProperty (ids::audioEnabled, true); }
        void setAudioEnabled (bool);

        double getVolumeDb() const        { return state.getProperty (ids::volumeDb, 0.0); }
        void   setVolumeDb (double);

        /** Fichiers WAV des sons ; vide = son par défaut. */
        juce::String getAccentFile() const { return state[ids::accentFile]; }
        juce::String getBeatFile() const   { return state[ids::beatFile]; }
        void setAccentFile (const juce::String&);
        void setBeatFile (const juce::String&);

        bool isMidiEnabled() const        { return state.getProperty (ids::midiEnabled, false); }
        void setMidiEnabled (bool);
        int  getMidiChannel() const       { return state.getProperty (ids::midiChannel, 10); }
        void setMidiChannel (int);
        int  getAccentNote() const        { return state.getProperty (ids::accentNote, 76); }
        void setAccentNote (int);
        int  getBeatNote() const          { return state.getProperty (ids::beatNote, 77); }
        void setBeatNote (int);
        int  getAccentVelocity() const    { return state.getProperty (ids::accentVelocity, 127); }
        void setAccentVelocity (int);
        int  getBeatVelocity() const      { return state.getProperty (ids::beatVelocity, 100); }
        void setBeatVelocity (int);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    /** Événement de la piste de contrôle : changement de tempo, de signature, ou
        appel de snapshot, à une position musicale de la chanson. */
    class ControlEvent
    {
    public:
        enum class Kind { tempo, timeSig, snapshot };

        ControlEvent() = default;
        ControlEvent (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }
        Kind getKind() const;

        int    getBar() const             { return state[ids::bar]; }
        double getBeatInBar() const       { return getKind() == Kind::timeSig ? 0.0 : (double) state[ids::beatInBar]; }
        void   setPosition (int bar, double beatInBar);    // une signature reste en début de mesure

        double getTempo() const           { return state.getProperty (ids::tempo, 120.0); }
        bool   hasTempoRamp() const       { return state[ids::tempoRamp]; }
        void   setTempo (double bpm, bool ramp);

        int  getNumerator() const         { return state.getProperty (ids::numerator, 4); }
        int  getDenominator() const       { return state.getProperty (ids::denominator, 4); }
        void setTimeSig (int numerator, int denominator);

        juce::String getSnapshotId() const { return state[ids::snapshot]; }
        void setSnapshotId (const juce::String&);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    /** Contenu d'un clip MIDI (positions en temps depuis le début du clip). */
    namespace midi
    {
        constexpr int programChange = -1;   // « contrôleur » d'un Program Change
        constexpr int sustain = 64;

        struct Note
        {
            double beat = 0.0, length = 0.25;
            int pitch = 60, velocity = 100;
        };

        /** CC (controller 0-127, value 0-127) ou Program Change (controller = programChange, value = programme). */
        struct Control
        {
            double beat = 0.0;
            int controller = sustain;
            int value = 0;
        };

        struct Content
        {
            std::vector<Note> notes;
            std::vector<Control> controls;

            void sort();
            juce::String toString() const;
            static Content fromString (const juce::String&);
        };

        /** « Sustain (CC 64) », « Modulation (CC 1) », « Program Change »… */
        juce::String controllerName (int controller);

        /** « C3 » (do central = 60 = C3, convention Yamaha / Studio One). */
        juce::String noteName (int pitch);
    }

    namespace automation
    {
        struct Point
        {
            double beat = 0.0;     // depuis le début de la chanson
            float value = 0.0f;    // normalisée 0..1
        };

        std::vector<Point> fromString (const juce::String&);
        juce::String toString (const std::vector<Point>&);   // trie les points

        /** Valeur de la courbe à une position (points triés). */
        float valueAt (const std::vector<Point>&, double beat);

        /** Ligne spéciale « Snapshots » : pas une courbe, mais les appels de snapshot de la
            chanson (ceux de la piste de contrôle), montrés et édités comme une ligne d'automation.
            Désactivée, elle coupe les appels de snapshot posés dans la chanson. */
        inline const juce::String snapshotLaneNode ("snapshots"), snapshotLaneParam ("recall");
    }

    /** Courbe d'automation d'un paramètre du rack, dans une chanson. */
    class AutomationLane
    {
    public:
        AutomationLane() = default;
        AutomationLane (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }
        juce::String getNodeId() const    { return state[ids::nodeId]; }
        juce::String getParamId() const   { return state[ids::paramId]; }

        bool isEnabled() const            { return state.getProperty (ids::enabled, true); }
        void setEnabled (bool);

        bool isSnapshotLane() const       { return getNodeId() == automation::snapshotLaneNode; }

        std::vector<automation::Point> getPoints() const   { return automation::fromString (state[ids::points]); }
        void setPoints (const std::vector<automation::Point>&);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    /** Clip MIDI posé sur une piste MIDI. */
    class MidiClip
    {
    public:
        MidiClip() = default;
        MidiClip (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getTrackId() const   { return state[ids::trackId]; }
        void setTrackId (const juce::String&);

        juce::String getName() const      { return state[ids::name]; }
        void setName (const juce::String&);

        double getStartBeat() const       { return state[ids::startBeat]; }
        void   setStartBeat (double);

        double getLengthBeats() const     { return state.getProperty (ids::lengthBeats, 4.0); }
        void   setLengthBeats (double);

        juce::String  getData() const     { return state[ids::midiData]; }
        midi::Content getContent() const  { return midi::Content::fromString (getData()); }
        void setContent (const midi::Content&);

        static constexpr double minLength = 0.25;

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    class Song
    {
    public:
        Song() = default;
        Song (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getName() const;
        void setName (const juce::String&);

        double getTempo() const;
        void   setTempo (double bpm);

        int  getNumerator() const;
        int  getDenominator() const;
        void setTimeSig (int numerator, int denominator);

        int  getLengthBars() const;
        void setLengthBars (int bars);

        EndAction getEndAction() const;
        void      setEndAction (EndAction);

        /** Sortie de la boucle de chanson (action de fin « boucle »). */
        LoopExit getLoopExit() const      { return (int) state[ids::loopExit] == 1 ? LoopExit::finish : LoopExit::immediate; }
        void     setLoopExit (LoopExit);

        /** Snapshot rappelé au début de la chanson (vide : aucun). */
        juce::String getSnapshotId() const  { return state[ids::snapshot]; }
        void setSnapshotId (const juce::String&);

        /** Grille des mesures : signature de la chanson, puis celles des parties
            (et des éventuels changements libres de TIME_SIGS). */
        musical::SongTimeline getTimeline() const;

        /** Points de tempo (chanson, parties, TEMPOS), relatifs au début de la chanson,
            triés, un seul par position ; le premier est toujours en 0. */
        using TempoPoint = musical::TempoPoint;
        std::vector<TempoPoint> getTempoPoints() const;
        double getTempoAt (double beatInSong) const;

        /** Conversions dans la chanson : temps (beats) <-> secondes depuis son début. */
        double beatToSeconds (double beatInSong) const    { return musical::beatToSeconds (getTempoPoints(), beatInSong); }
        double secondsToBeat (double secondsInSong) const { return musical::secondsToBeat (getTempoPoints(), secondsInSong); }

        double getLengthInBeats() const                   { return getTimeline().lengthInBeats(); }
        double getLengthInSeconds() const                 { return beatToSeconds (getLengthInBeats()); }

        // --- Pistes de la chanson (création / suppression : Show::addTrack / removeTrack) ---
        int   getNumTracks() const;
        Track getTrack (int index) const;
        Track getTrackById (const juce::String& trackId) const;

        // --- Parties (toujours triées par mesure) ---------------------------
        int  getNumParts() const;
        Part getPart (int index) const;
        int  indexOfPart (const juce::String& partId) const;
        Part addPart (const juce::String& name, int bar);
        void removePart (int index);
        std::vector<int> getPartBars() const;

        // --- Événements audio ------------------------------------------------
        int        getNumEvents() const;
        AudioEvent getEvent (int index) const;
        AudioEvent getEventById (const juce::String& eventId) const;
        AudioEvent addAudioEvent (const juce::String& trackId, const juce::File&,
                                  double startBeat, double lengthSeconds);
        void       removeEvent (const AudioEvent&);

        /** Libère une plage (en secondes) d'une piste audio : les événements qui la recouvrent
            sont raccourcis, coupés en deux ou supprimés (enregistrement en remplacement). */
        void       clearAudioRange (const juce::String& trackId, double startSeconds, double endSeconds);

        // --- Piste de contrôle --------------------------------------------------
        int          getNumControls() const;
        ControlEvent getControl (int index) const;
        ControlEvent getControlById (const juce::String& controlId) const;
        ControlEvent addTempoControl (int bar, double beatInBar, double bpm, bool ramp);
        ControlEvent addTimeSigControl (int bar, int numerator, int denominator);
        ControlEvent addSnapshotControl (int bar, double beatInBar, const juce::String& snapshotId);
        void         removeControl (const ControlEvent&);

        // --- Clips MIDI ----------------------------------------------------------
        int      getNumMidiClips() const;
        MidiClip getMidiClip (int index) const;
        MidiClip getMidiClipById (const juce::String& clipId) const;
        MidiClip addMidiClip (const juce::String& trackId, double startBeat, double lengthBeats,
                              const juce::String& name, const midi::Content& = {});
        MidiClip duplicateMidiClip (const MidiClip&, double newStartBeat);
        void     removeMidiClip (const MidiClip&);

        // --- Automation --------------------------------------------------------
        int            getNumAutomationLanes() const;
        AutomationLane getAutomationLane (int index) const;
        AutomationLane getAutomationLaneById (const juce::String& laneId) const;
        AutomationLane findAutomationLane (const juce::String& nodeId, const juce::String& paramId) const;
        AutomationLane addAutomationLane (const juce::String& nodeId, const juce::String& paramId);
        void           removeAutomationLane (const AutomationLane&);

        /** Ligne « Snapshots » de la chanson (invalide s'il n'y en a pas). */
        AutomationLane getSnapshotLane() const
        {
            return findAutomationLane (automation::snapshotLaneNode, automation::snapshotLaneParam);
        }

        /** Les appels de snapshot de la piste de contrôle sont-ils joués ? (Ligne absente : oui.) */
        bool areSnapshotCallsEnabled() const
        {
            auto lane = getSnapshotLane();
            return ! lane.isValid() || lane.isEnabled();
        }

        /** Position en temps (noires depuis le début) d'un événement de contrôle. */
        double getControlBeat (const ControlEvent&, const musical::SongTimeline&) const;

        juce::ValueTree state;

    private:
        juce::ValueTree getPartsTree() const;
        juce::ValueTree getTracksTree() const;
        juce::ValueTree getEventsTree() const;
        juce::ValueTree getControlsTree() const;
        juce::ValueTree getMidiClipsTree() const;
        juce::ValueTree getAutomationTree() const;
        ControlEvent addControl (const juce::String& kind, int bar, double beatInBar);
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    /** Une setlist : liste ordonnée de références vers des chansons. */
    class Setlist
    {
    public:
        Setlist() = default;
        Setlist (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getName() const      { return state[ids::name]; }
        void setName (const juce::String&);

        int  getNumEntries() const        { return state.getNumChildren(); }
        juce::String getSongId (int entryIndex) const;

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    //==========================================================================
    namespace rack
    {
        // Types de nodes
        inline const juce::String audioIn  ("audioIn"),  audioOut ("audioOut"),
                                  midiIn   ("midiIn"),   midiOut  ("midiOut"),
                                  click    ("click"),    track    ("track"),
                                  plugin   ("plugin"),   module   ("module"),
                                  console  ("console");   // console des E/S de l'interface (cachée dans le rack)

        constexpr int midiChannel = -1;   // « canal » d'une connexion MIDI
        // Entrées / sorties MIDI en plus d'un module (séquenceur euclidien, enregistreur) :
        // -2 pour la 1re, -3 pour la 2e…
        constexpr int extraMidiChannel (int index)   { return midiChannel - 1 - index; }

        /** Identifiant de la node d'une piste. Les nodes fixes ont pour identifiant leur type. */
        inline juce::String trackNodeId (const juce::String& trackId)   { return "track:" + trackId; }
    }

    class RackNode
    {
    public:
        RackNode() = default;
        RackNode (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }
        juce::String getType() const      { return state[ids::type]; }
        bool isPlugin() const             { return getType() == rack::plugin; }
        bool isModule() const             { return getType() == rack::module; }
        bool isRemovable() const          { return isPlugin() || isModule(); }
        bool hasSavedState() const        { return isPlugin() || isModule() || getType() == rack::console; }   // état enregistré dans pluginState

        // Module utilitaire (Level, Mixer, Router, MIDI Filter)
        juce::String getModuleType() const { return state[ids::moduleType]; }
        int  getModuleInputs() const      { return state.getProperty (ids::modInputs, 1); }
        int  getModuleOutputs() const     { return state.getProperty (ids::modOutputs, 1); }
        bool isModuleStereo() const       { return state.getProperty (ids::stereo, false); }
        int  getModuleMidiInputs() const  { return state.getProperty (ids::modMidiInputs, 0); }   // enregistreur
        void setModuleConfig (int inputs, int outputs, bool stereo, int midiInputs = 0);

        // Couleur choisie par l'utilisateur (sinon : couleur par défaut du type de node)
        bool hasCustomColour() const      { return state[ids::colour].toString().isNotEmpty(); }
        juce::Colour getCustomColour() const;
        void setCustomColour (juce::Colour);
        void clearCustomColour();

        /** Arrêt forcé : la node est déchargée de la mémoire et le signal passe tel quel.
            Ce n'est pas un paramètre (ni MIDI, ni macro, ni snapshot, ni automation) :
            seule une action manuelle la change, et elle n'est pas annulable (Ctrl+Z). */
        bool isForcedStop() const         { return state[ids::forcedStop]; }
        void setForcedStop (bool);

        /** Nodes Entrées / Sorties MIDI : appareils MIDI vus par ce show, dans l'ordre de leurs broches
            (stable : un appareil absent garde sa place et ses câbles). Non annulable. */
        juce::StringArray getMidiPorts() const;
        void setMidiPorts (const juce::StringArray&);

        /** Modules hardware : ports montés, dans l'ordre des broches (doublons permis) ; noms des
            canaux de l'interface (audio) ou des appareils (MIDI). Annulable. */
        juce::StringArray getHardwarePorts() const;
        void setHardwarePorts (const juce::StringArray&);

        // Sample launcher : texte de la touche et samples (plage de vélocité de chacun)
        struct SampleSlot
        {
            juce::ValueTree state;
            juce::File file;
            int velocityLow = 1, velocityHigh = 127;
            double gainDb = 0.0;

            /** Décalage en secondes : > 0, le son part après le coup ; < 0, son début est sauté. */
            double offset = 0.0;

            /** Enveloppe de volume : `beat` = secondes depuis le début du fichier (elle suit donc
                le son quand on le décale), valeur 0..1. Vide : 100 % partout. */
            std::vector<automation::Point> envelope;
        };

        juce::String getPadLabel() const  { return state[ids::padLabel]; }
        void setPadLabel (const juce::String&);
        int  getNumSamples() const;
        SampleSlot getSample (int index) const;
        void addSample (const juce::File&, int velocityLow, int velocityHigh);
        void removeSample (int index);
        void setSampleRange (int index, int velocityLow, int velocityHigh);
        void setSampleGain (int index, double gainDb);
        void setSampleOffset (int index, double seconds);
        void setSampleEnvelope (int index, const std::vector<automation::Point>&);

        /** Nom donné à une entrée / sortie (vide : nom par défaut). */
        juce::String getPinName (bool isInput, const juce::String& key) const;
        void setPinName (bool isInput, const juce::String& key, const juce::String& name);
        juce::String getTrackId() const   { return state[ids::trackId]; }

        /** Nom affiché. Les nodes fixes (entrées / sorties de l'interface, clic, console) gardent
            leur nom français dans le fichier du show et sont traduites ici, à l'affichage : un show
            reste identique quelle que soit la langue. */
        juce::String getName() const
        {
            auto type = getType();
            auto fixed = type == rack::audioIn || type == rack::audioOut || type == rack::midiIn
                      || type == rack::midiOut || type == rack::click || type == rack::console;
            return fixed ? juce::translate (state[ids::name].toString()) : state[ids::name].toString();
        }
        void setName (const juce::String&);

        juce::Point<float> getPosition() const { return { (float) state[ids::x], (float) state[ids::y] }; }
        void setPosition (juce::Point<float>);

        // Plugin
        juce::String getPluginDescription() const   { return state[ids::plugin]; }       // XML
        juce::String getPluginState() const         { return state[ids::pluginState]; }  // base64
        void setPluginState (const juce::String&);    // non annulable (capturé à l'enregistrement)

        bool isBypassed() const           { return state[ids::bypassed]; }
        void setBypassed (bool);

        // Activité par chanson : un plugin inactif dans une chanson y est éteint (zéro CPU).
        bool isAlwaysActive() const       { return state.getProperty (ids::alwaysActive, true); }
        juce::StringArray getActiveSongIds() const;
        bool isActiveInSong (const juce::String& songId) const;
        void setActivity (bool always, const juce::StringArray& songIds);

        // Snapshots. Par paramètre, c'est un choix explicite (opt-in) : un paramètre n'est
        // rappelé que s'il a été coché. La node entière peut aussi être écartée.
        bool isSnapshotExcluded() const   { return state[ids::snapshotExcluded]; }
        void setSnapshotExcluded (bool);
        bool isParameterInSnapshots (const juce::String& paramId) const;
        void setParametersInSnapshots (const juce::StringArray& paramIds, bool included);

        // Dernières broches connues (pour dessiner un plugin introuvable)
        struct Pins { int numIns = 0, numOuts = 0; bool midiIn = false, midiOut = false; };
        Pins getStoredPins() const;
        void storePins (const Pins&);                 // non annulable

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    class RackConnection
    {
    public:
        RackConnection() = default;
        explicit RackConnection (juce::ValueTree v) : state (std::move (v)) {}

        bool isValid() const                  { return state.isValid(); }
        juce::String getSourceNode() const    { return state[ids::sourceNode]; }
        int getSourceChannel() const          { return state[ids::sourceChannel]; }
        juce::String getDestNode() const      { return state[ids::destNode]; }
        int getDestChannel() const            { return state[ids::destChannel]; }
        bool isMidi() const                   { return getSourceChannel() <= rack::midiChannel; }

        /** Sortie MIDI en plus (modules à plusieurs sorties MIDI) : 0, 1… ; -1 pour la sortie normale. */
        int getExtraMidiOutput() const        { return rack::midiChannel - getSourceChannel() - 1; }

        juce::ValueTree state;
    };

    /** Snapshot : valeurs des paramètres du rack, par node. */
    class Snapshot
    {
    public:
        Snapshot() = default;
        Snapshot (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }
        juce::String getName() const      { return state[ids::name]; }
        void setName (const juce::String&);

        /** Remplace toutes les valeurs mémorisées : nodeId -> lignes « paramId<TAB>valeur ». */
        void setValues (const std::map<juce::String, juce::String>& valuesByNode);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    /** Assignation MIDI d'un paramètre (MIDI learn). */
    class MidiMapping
    {
    public:
        MidiMapping() = default;
        explicit MidiMapping (juce::ValueTree v) : state (std::move (v)) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getNodeId() const    { return state[ids::nodeId]; }
        juce::String getParamId() const   { return state[ids::paramId]; }
        juce::String getDevice() const    { return state[ids::device]; }     // vide = tous les ports
        int   getChannel() const          { return state[ids::channel]; }    // 0 = tous
        int   getCC() const               { return state[ids::cc]; }
        float getMin() const              { return state.getProperty (ids::minValue, 0.0f); }
        float getMax() const              { return state.getProperty (ids::maxValue, 1.0f); }
        bool  isToggle() const            { return state[ids::toggle]; }

        /** « CC 7 · canal 1 · tous les ports » */
        juce::String describe() const;

        juce::ValueTree state;
    };

    /** Oscillateur basse fréquence. Sa sortie (0..1) vaut offset + amplitude × (onde + 1) / 2,
        bornée à 0..1 ; chaque cible la reçoit ramenée dans sa plage [min, max]. */
    class Lfo
    {
    public:
        enum class Shape { sine = 0, square = 1, triangle = 2 };

        struct Target
        {
            juce::String nodeId, paramId;
            float min = 0.0f, max = 1.0f;
        };

        Lfo() = default;
        Lfo (juce::ValueTree v, juce::UndoManager* um) : state (std::move (v)), undo (um) {}

        bool isValid() const              { return state.isValid(); }
        juce::String getId() const        { return state[ids::id]; }

        juce::String getName() const      { return state[ids::name]; }
        void setName (const juce::String&);

        Shape getShape() const            { return (Shape) (int) state.getProperty (ids::shape, 0); }
        void  setShape (Shape);

        float getAmplitude() const        { return state.getProperty (ids::amplitude, 1.0f); }
        void  setAmplitude (float);
        float getOffset() const           { return state.getProperty (ids::lfoOffset, 0.0f); }
        void  setOffset (float);

        bool   isSynced() const           { return state.getProperty (ids::sync, true); }
        void   setSynced (bool);
        double getHz() const              { return state.getProperty (ids::hz, 1.0); }
        void   setHz (double);
        double getCycleBeats() const      { return state.getProperty (ids::cycleBeats, 4.0); }
        void   setCycleBeats (double);
        float  getPhase() const           { return state.getProperty (ids::phase, 0.0f); }
        void   setPhase (float);

        int    getNumTargets() const      { return state.getNumChildren(); }
        Target getTarget (int index) const;
        void   addTarget (const juce::String& nodeId, const juce::String& paramId);
        void   removeTarget (int index);
        void   setTargetRange (int index, float min, float max);

        /** Onde (-1..1) à une phase (en tours). */
        static float waveAt (Shape, double phase);

        juce::ValueTree state;

    private:
        juce::UndoManager* undo = nullptr;
    };

    /** Durée formatée « m:ss » ou « h:mm:ss ». */
    juce::String formatDuration (double seconds);

    //==========================================================================
    class Show
    {
    public:
        Show();
        explicit Show (juce::ValueTree existingState);

        static std::unique_ptr<Show> createDemo();

        juce::ValueTree&   getState()             { return state; }
        juce::UndoManager& getUndoManager()       { return undoManager; }

        juce::String getName() const;
        void setName (const juce::String&);

        // --- Chansons (ordre physique) -------------------------------------
        int  getNumSongs() const;
        Song getSong (int index) const;
        Song getSongById (const juce::String& id) const;
        int  indexOfSong (const Song&) const;

        /** Crée une chanson dans la bibliothèque (sans l'ajouter à une setlist). */
        Song addSong (const juce::String& name);

        /** Supprime la chanson de la bibliothèque et de toutes les setlists. */
        void removeSong (const Song&);

        // --- Pistes (chaque chanson a les siennes) ---------------------------
        /** Piste de n'importe quelle chanson. */
        Track getTrackById (const juce::String& id) const;

        /** Chanson à laquelle appartient une piste. */
        Song getSongOfTrack (const juce::String& trackId) const;

        /** Nouvelle piste dans une chanson, et sa node dans le rack : audio (câblée vers
            les sorties 1-2) ou MIDI (câblée vers la sortie MIDI). */
        Track addTrack (const Song&, const juce::String& name, bool midi = false);

        /** Supprime la piste, ses événements / clips, sa node, ses câbles et son automation. */
        void  removeTrack (const Track&);

        // --- Setlists ---------------------------------------------------------
        int     getNumSetlists() const;
        Setlist getSetlist (int index) const;
        int     getActiveSetlistIndex() const;
        Setlist getActiveSetlist() const;
        void    setActiveSetlist (int index);          // non annulable : commande de jeu

        Setlist addSetlist (const juce::String& name);          // devient active
        Setlist duplicateSetlist (const Setlist&);               // devient active
        void    removeSetlist (const Setlist&);                  // il en reste toujours une

        // --- Setlist active (celle que joue le moteur) ----------------------
        int  getSetlistSize() const;
        Song getSetlistSong (int entryIndex) const;
        int  findSetlistEntry (const juce::String& songId) const;
        void moveSetlistEntry (int fromIndex, int toIndex);
        void insertSetlistEntry (const juce::String& songId, int index);   // -1 : à la fin
        void removeSetlistEntry (int index);

        /** Durée de la setlist active ; une chanson en boucle compte pour un passage. */
        double getSetlistDuration() const;

        // --- Clic -------------------------------------------------------------
        ClickSettings getClick() const;

        // --- Snapshots ----------------------------------------------------------
        int      getNumSnapshots() const;
        Snapshot getSnapshot (int index) const;
        int      indexOfSnapshot (const juce::String& snapshotId) const;   // -1 si absent
        Snapshot addSnapshot (const juce::String& name);
        void     removeSnapshot (const Snapshot&);
        void     moveSnapshot (int fromIndex, int toIndex);

        // Rappel par Program Change
        bool isSnapshotPcEnabled() const;
        int  getSnapshotPcChannel() const;              // 0 = tous
        juce::String getSnapshotPcDevice() const;       // vide = tous
        void setSnapshotPc (bool enabled, int channel, const juce::String& device);

        // --- Rack -------------------------------------------------------------
        juce::ValueTree getRackTree() const     { return state.getChildWithName (ids::RACK); }

        int      getNumRackNodes() const;
        RackNode getRackNode (int index) const;
        RackNode getRackNodeById (const juce::String& nodeId) const;

        /** Ajoute un plugin (description : XML de juce::PluginDescription). */
        RackNode addPluginNode (const juce::String& name, const juce::String& description, juce::Point<float> position);

        /** Ajoute un module utilitaire, avec sa configuration par défaut. */
        RackNode addModuleNode (const juce::String& moduleType, const juce::String& name, juce::Point<float> position);

        /** Supprime une node et ses connexions (seulement les plugins et modules). */
        void removeRackNode (const RackNode&);

        int  getNumConnections() const;
        RackConnection getConnection (int index) const;
        bool hasConnection (const juce::String& sourceNode, int sourceChannel,
                            const juce::String& destNode, int destChannel) const;
        void addConnection (const juce::String& sourceNode, int sourceChannel,
                            const juce::String& destNode, int destChannel);
        void removeConnection (const RackConnection&);

        /** Copie de nodes (plugins et modules seulement) et des câbles qui les relient entre eux,
            positions relatives au coin haut-gauche, actives dans toutes les chansons.
            C'est le contenu d'un blueprint. */
        juce::ValueTree copyRackNodes (const juce::StringArray& nodeIds) const;

        /** Insère une copie (copyRackNodes) avec de nouveaux identifiants, son coin haut-gauche
            en topLeft. Annulable (l'appelant ouvre la transaction). Renvoie les ids créés. */
        juce::StringArray pasteRackNodes (const juce::ValueTree& copy, juce::Point<float> topLeft);

        // --- LFO ---------------------------------------------------------------
        int  getNumLfos() const;
        Lfo  getLfo (int index) const;
        Lfo  getLfoById (const juce::String& lfoId) const;
        Lfo  addLfo (const juce::String& name);
        void removeLfo (const Lfo&);
        juce::ValueTree getLfosTree() const   { return state.getChildWithName (ids::LFOS); }

        // --- Assignations MIDI ------------------------------------------------
        int         getNumMidiMappings() const;
        MidiMapping getMidiMapping (int index) const;
        MidiMapping findMidiMapping (const juce::String& nodeId, const juce::String& paramId) const;

        /** Crée ou remplace l'assignation du paramètre. */
        void setMidiMapping (const juce::String& nodeId, const juce::String& paramId,
                             const juce::String& device, int channel, int cc,
                             float min, float max, bool toggle);
        void removeMidiMapping (const juce::String& nodeId, const juce::String& paramId);

    private:
        juce::ValueTree getSongsTree() const   { return state.getChildWithName (ids::SONGS); }
        juce::ValueTree getSnapshotsTree() const { return state.getChildWithName (ids::SNAPSHOTS); }
        juce::ValueTree getSetlistsTree() const { return state.getChildWithName (ids::SETLISTS); }
        juce::ValueTree getSetlistTree() const  { return getActiveSetlist().state; }
        void ensureStructure();
        void migrateSharedTracks();   // projets d'avant : pistes communes -> pistes par chanson
        void ensureRack();
        void migrateModuleNames();   // anciens noms par défaut des modules MIDI -> nouveaux
        RackNode addFixedNode (const juce::String& type, const juce::String& nodeId,
                               const juce::String& name, juce::Point<float>, juce::UndoManager*);
        void removeConnectionsOf (const juce::String& nodeId);
        void addConnectionWithUndo (const juce::String& sourceNode, int sourceChannel,
                                    const juce::String& destNode, int destChannel, juce::UndoManager*);
        juce::ValueTree getNodesTree() const        { return getRackTree().getChildWithName (ids::NODES); }
        juce::ValueTree getConnectionsTree() const  { return getRackTree().getChildWithName (ids::CONNECTIONS); }
        juce::ValueTree getMappingsTree() const     { return getRackTree().getChildWithName (ids::MAPPINGS); }
        void removeMappingsOf (const juce::String& nodeId);
        void removeAutomationOf (const juce::String& nodeId);   // dans toutes les chansons
        void removeLfoTargetsOf (const juce::String& nodeId);

        juce::ValueTree           state;
        mutable juce::UndoManager undoManager;   // mutable : les poignées en ont besoin

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Show)
    };
}
