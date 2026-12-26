#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine/ShowEngine.h"
#include "MidiEditor.h"

/**
    Onglet Timeline : la chanson courante, façon DAW.

      - Règle : parties (couleurs), mesures ; clic / glisser = tête de lecture.
      - Ligne « Contrôles » : changements de tempo, de signature, appels de snapshot.
          double-clic sur la ligne    créer un événement
          glisser un marqueur         le déplacer (une signature reste en début de mesure)
          double-clic sur un marqueur le modifier ; clic droit ou Suppr : le supprimer
      - Pistes audio : nom, mute, solo, volume ; pistes MIDI : nom, mute, solo, canal de sortie.
        « + Piste » : audio ou MIDI ; clic droit sur l'en-tête = MIDI learn, supprimer.
      - Clips MIDI (pistes MIDI) :
          double-clic sur la piste    nouveau clip d'une mesure, ouvert dans l'éditeur
          double-clic sur un clip     éditeur MIDI (notes, vélocités, CC, sustain, PC)
          glisser                     déplacer (vers une autre piste MIDI aussi) ; bord droit : longueur
          clic droit                  éditer, renommer, dupliquer, supprimer
          fichiers .mid déposés       un clip par fichier
      - Automation (sous les pistes, une ligne par paramètre, propre à chaque chanson) :
          « + Automation »            choisir une node du rack puis un paramètre,
                                      ou « Appels de snapshot » (une ligne dédiée aux snapshots)
          double-clic                 ajouter un point ; sur un point : saisir sa valeur
          clic droit sur un point     le supprimer
          glisser un point            le déplacer (temps, avec magnétisme, et valeur)
          en-tête                     activer / désactiver la ligne ; clic droit : effacer, supprimer
      - Événements audio :
          glisser le corps        déplacer (aussi vers une autre piste)
          glisser un bord         découper (non destructif)
          poignées en haut        fondu d'entrée / de sortie (coins), gain (centre)
          clic droit              normaliser à 0 dB, gain à 0 dB, supprimer…
          Suppr                   supprimer
      - Glisser-déposer de fichiers audio depuis l'Explorateur / le Finder :
          sur une piste           les fichiers s'enchaînent sur cette piste
          sous les pistes         une nouvelle piste par fichier (pratique pour des stems)
      - Molette : défilement ; Maj + molette : horizontal ; Ctrl/Cmd + molette : zoom.
      - Magnétisme sur les temps (sur les mesures en zoom arrière) ; Alt pour le désactiver.

    Tout passe par le modèle du show (annulable) ; le moteur suit.
*/
class TimelineView : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     private juce::ChangeListener,
                     private juce::ValueTree::Listener,
                     private juce::AsyncUpdater,
                     private juce::ScrollBar::Listener,
                     private juce::Timer
{
public:
    explicit TimelineView (ShowEngine&);
    ~TimelineView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

private:
    class TrackHeader;
    class AutomationHeader;

    enum class DragMode { none, move, trimStart, trimEnd, fadeIn, fadeOut, gain, playhead, control, automationPoint };

    struct Hit
    {
        juce::String eventId;
        DragMode mode = DragMode::none;
    };

    struct EventGeometry
    {
        juce::Rectangle<float> bounds;
        float fadeInX = 0.0f, fadeOutX = 0.0f;
        float songEndX = 0.0f;
    };

    // --- Accès ---------------------------------------------------------------
    rc::Show& show()                        { return engine.getShow(); }
    rc::Song  currentSong();
    int  numTracks()                        { auto s = currentSong(); return s.isValid() ? s.getNumTracks() : 0; }
    rc::Track trackAt (int index)           { return currentSong().getTrack (index); }
    int  trackIndexOf (const juce::String& trackId);
    int  trackIndexAt (float y);
    void beginEdit()                        { show().getUndoManager().beginNewTransaction(); }

    // --- Géométrie -----------------------------------------------------------
    juce::Rectangle<int> getRulerArea() const;
    juce::Rectangle<int> getLaneArea() const;
    juce::Rectangle<int> getControlArea() const;
    float  beatToX (double beat) const;
    double xToBeat (float x) const;
    float  trackTop (int index) const;
    double visibleBeats() const;
    EventGeometry geometryOf (const rc::Song&, const rc::AudioEvent&);
    double snapBeat (const rc::Song&, double beat, const juce::ModifierKeys&) const;
    Hit hitTestAt (juce::Point<float>);

    // --- Dessin --------------------------------------------------------------
    void paintRuler (juce::Graphics&, const rc::Song&);
    void paintLanes (juce::Graphics&, const rc::Song&);
    void paintEvent (juce::Graphics&, const rc::Song&, const rc::AudioEvent&);
    void paintWaveform (juce::Graphics&, const rc::Song&, const rc::AudioEvent&, juce::Rectangle<float>);
    void paintPlayhead (juce::Graphics&);
    juce::AudioThumbnail* getThumbnail (const juce::File&);
    bool isMissing (const juce::File&);   // fichier absent (mémorisé : pas d'accès disque à chaque image)
    double getFileLength (const juce::File&);

    // --- Actions -------------------------------------------------------------
    void addFiles (const juce::StringArray& paths, double startBeat, juce::String targetTrackId);
    void chooseFilesToImport (double startBeat, juce::String targetTrackId);
    void showEventMenu (const juce::String& eventId);
    void showLaneMenu (double beat, const juce::String& trackId);

    // Clips MIDI
    juce::Rectangle<float> midiClipBounds (const rc::Song&, const rc::MidiClip&);
    void paintMidiClip (juce::Graphics&, const rc::Song&, const rc::MidiClip&);
    const rc::midi::Content& contentOf (const rc::MidiClip&);
    void showMidiClipMenu (const juce::String& clipId);
    void addMidiClipAt (double beat, const juce::String& trackId);
    void openMidiEditor (const juce::String& clipId);
    void renameMidiClip (const juce::String& clipId);
    bool isMidiTrack (const juce::String& trackId);
    void showAddTrackMenu();

    // Automation
    float automationTop (int laneIndex);
    int   automationIndexAt (float y);
    float contentHeight();
    float automationValueToY (int laneIndex, float value);
    float automationYToValue (int laneIndex, float y);
    int   automationPointAt (int laneIndex, const std::vector<rc::automation::Point>&, juce::Point<float>);
    void  paintAutomation (juce::Graphics&, const rc::Song&);
    void  showAddAutomationMenu();
    void  showAutomationLaneMenu (const juce::String& laneId);
    void  addAutomationLane (const juce::String& nodeId, const juce::String& paramId);
    bool  automationMouseDown (const juce::MouseEvent&);
    bool  automationDoubleClick (const juce::MouseEvent&);
    void  askAutomationValue (const juce::String& laneId, int pointIndex);
    juce::String nodeTitle (const rc::RackNode&);
    juce::String automationTitle (const rc::AutomationLane&);
    juce::AudioProcessorParameter* automationParameter (const rc::AutomationLane&);

    // Piste de contrôle
    void paintControls (juce::Graphics&, const rc::Song&);
    juce::Rectangle<float> controlTag (const rc::Song&, const rc::ControlEvent&, const rc::musical::SongTimeline&);
    juce::String controlLabel (const rc::ControlEvent&);
    juce::String controlAt (juce::Point<float>);
    void showControlCreateMenu (double beat);
    void showControlMenu (const juce::String& controlId);

    // Ligne « Snapshots » (ligne d'automation spéciale : les appels de snapshot de la chanson)
    void paintSnapshotLane (juce::Graphics&, const rc::Song&, const rc::AutomationLane&, float top);
    juce::Rectangle<float> snapshotTag (const rc::ControlEvent&, double beat, float top);
    juce::String snapshotCallAt (const rc::Song&, float top, juce::Point<float>);
    bool snapshotLaneMouseDown (const juce::MouseEvent&, const rc::Song&, const rc::AutomationLane&, float top);
    void showSnapshotCallMenu (double beat, const juce::String& laneId);
    juce::String currentSnapshotName();
    void openControlEditor (const juce::String& controlId, juce::Rectangle<int> screenArea);
    void showTrackMenu (const juce::String& trackId);
    void deleteSelectedEvent();
    void normalise (const juce::String& eventId);
    void zoomAround (float x, double factor);
    void selectTrack (const juce::String& trackId);

    // --- Mise à jour ---------------------------------------------------------
    void attachToShow();
    void refreshAll();
    void rebuildHeaders();
    void layoutHeaders();
    void clampScroll();
    void updateScrollBar();
    void updateToolbar();

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override              { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override       { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override               { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override       { refreshAll(); }
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void timerCallback() override;

    //==========================================================================
    static constexpr int toolbarHeight = 40;
    static constexpr int partsStripHeight = 20;
    static constexpr int barsStripHeight = 22;
    static constexpr int controlLaneHeight = 30;
    static constexpr int headerWidth = 210;
    static constexpr int trackHeight = 84;
    static constexpr int automationHeight = 64;
    static constexpr int scrollBarHeight = 14;

    ShowEngine&     engine;
    juce::ValueTree listenedState;

    juce::String shownSongId, selectedEventId, selectedTrackId;
    double pixelsPerBeat = 24.0;
    double scrollBeat = 0.0;
    float  scrollY = 0.0f;
    float  lastPlayheadX = -1.0f;
    float  dropX = -1.0f;

    // Glisser en cours
    DragMode dragMode = DragMode::none;
    juce::String dragEventId, selectedControlId;
    double downBeat = 0.0;
    float  downY = 0.0f;
    struct { double startBeat, offset, length, gainDb, fadeIn, fadeOut; } original {};   // length : en temps pour un clip MIDI
    bool dragIsMidiClip = false;
    juce::String dragLaneId;
    int dragPoint = -1;
    std::vector<rc::automation::Point> dragPoints;

    // Clips MIDI : contenu lu une fois par modification (clé : identifiant du clip)
    std::map<juce::String, std::pair<juce::String, rc::midi::Content>> clipContents;
    std::unique_ptr<MidiEditorWindow> midiEditorWindow;
    std::unique_ptr<juce::AlertWindow> nameDialog;

    // Formes d'onde
    juce::AudioThumbnailCache thumbnailCache { 64 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbnails;
    std::map<juce::String, double> fileLengths;
    std::map<juce::String, bool> missingFiles;   // revérifiés toutes les 2 s
    int missingCheckTicks = 0;

    // Composants
    juce::Label        songLabel, hintLabel;
    juce::TextButton   addTrackButton, importButton, zoomInButton, zoomOutButton, automationButton;
    juce::ToggleButton snapToggle;
    juce::Component    headerContainer;
    juce::OwnedArray<TrackHeader> headers;
    juce::OwnedArray<AutomationHeader> automationHeaders;
    juce::ScrollBar    hScroll { false };

    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimelineView)
};
