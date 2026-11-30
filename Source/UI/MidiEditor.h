#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/ShowEngine.h"

/**
    Éditeur d'un clip MIDI (fenêtre séparée) : piano roll, vélocités, contrôleurs.

      Notes
        double-clic dans la grille      ajouter une note (longueur : la dernière utilisée)
        double-clic sur une note        la supprimer
        glisser une note                la déplacer (temps et hauteur), avec toute la sélection
        glisser le bord droit           changer la durée (de toute la sélection)
        glisser dans le vide            sélection au lasso ; Maj : ajoute à la sélection
        clic sur le clavier             écouter une note
      Vélocités (sous la grille)
        glisser                         peindre les vélocités ; sur une note sélectionnée :
                                        toute la sélection prend la valeur
      Contrôleurs (ligne du bas, contrôleur choisi dans la barre d'outils)
        double-clic                     ajouter un point (sustain : haut = enfoncé, bas = relâché)
        glisser un point                le déplacer ; double-clic / clic droit : le supprimer
        Program Change                  même principe : la hauteur donne le numéro de programme
      Clavier
        Suppr          supprimer la sélection        Ctrl+A   tout sélectionner
        Haut / Bas     transposer (Maj : octave)     Gauche / Droite : déplacer d'un pas de grille
        Q              quantifier les débuts         Ctrl+D   dupliquer la sélection
        Ctrl+Z / Ctrl+Maj+Z   annuler / rétablir     (les raccourcis de jeu restent actifs)
      Alt pendant un glisser : sans magnétisme.

    Le clip est relu dans le modèle à chaque modification extérieure (annuler…).
    Chaque geste est une étape d'annulation.
*/
class MidiEditor : public juce::Component,
                   private juce::ValueTree::Listener,
                   private juce::AsyncUpdater,
                   private juce::ScrollBar::Listener,
                   private juce::Timer
{
public:
    MidiEditor (ShowEngine&, juce::String songId, juce::String clipId);
    ~MidiEditor() override;

    const juce::String& getClipId() const noexcept   { return clipId; }

    /** Appelé (de façon asynchrone) quand le clip disparaît (supprimé, show remplacé). */
    std::function<void()> onClipGone;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    enum class Drag { none, moveNotes, resizeNotes, lasso, velocity, controlPoint, keyboard };

    // --- Accès au modèle -------------------------------------------------------
    rc::Song     song() const;
    rc::MidiClip clip() const;
    void reloadFromModel();
    void commit();                       // contenu local -> modèle
    void beginGesture();
    void updateTitle();

    // --- Géométrie --------------------------------------------------------------
    juce::Rectangle<int> rulerArea() const;
    juce::Rectangle<int> noteArea() const;
    juce::Rectangle<int> keyboardArea() const;
    juce::Rectangle<int> velocityArea() const;
    juce::Rectangle<int> controllerArea() const;

    float  beatToX (double clipBeat) const;
    double xToBeat (float x) const;
    float  pitchToY (int pitch) const;
    int    yToPitch (float y) const;
    juce::Rectangle<float> noteBounds (const rc::midi::Note&) const;

    double gridStep() const;             // en temps (noires) ; 0 = libre
    double snap (double clipBeat, const juce::ModifierKeys&, bool floorToCell = false) const;

    int noteAt (juce::Point<float>, bool& onRightEdge) const;
    int controlPointAt (juce::Point<float>) const;
    int valueAtY (float y) const;        // 0-127 dans la ligne des contrôleurs

    // --- Dessin -------------------------------------------------------------------
    void paintRuler (juce::Graphics&, const rc::Song&);
    void paintGrid (juce::Graphics&, const rc::Song&, juce::Rectangle<int> area, bool rows);
    void paintNotes (juce::Graphics&);
    void paintKeyboard (juce::Graphics&);
    void paintVelocities (juce::Graphics&);
    void paintControllers (juce::Graphics&);
    void paintPlayhead (juce::Graphics&);

    // --- Édition ------------------------------------------------------------------
    void selectOnly (int index);
    bool isSelected (int index) const;
    std::vector<int> selectedIndices() const;
    void deleteSelection();
    void transposeSelection (int semitones);
    void moveSelection (double beats);
    void quantizeSelection();
    void duplicateSelection();
    bool setVelocityAt (float x, int value, bool wholeSelection);   // vrai si une vélocité a changé

    void startPreview (int pitch, int velocity);
    void stopPreview();
    void previewBriefly (int pitch, int velocity);   // note courte (ajout, transposition)

    void rebuildControllerBox();
    void updateScrollBars();
    void clampScroll();
    void zoomAround (float x, double factor);

    // --- Rappels ------------------------------------------------------------------
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override  { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override                {}
    void handleAsyncUpdate() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void timerCallback() override;

    //==========================================================================
    static constexpr int toolbarHeight = 38, rulerHeight = 22, keyboardWidth = 64;
    static constexpr int velocityHeight = 72, controllerHeight = 96, scrollBarSize = 14, laneGap = 4;

    ShowEngine& engine;
    const juce::String songId, clipId;
    juce::ValueTree listenedState;

    rc::midi::Content content;           // copie de travail (pas forcément triée)
    std::vector<char> selection;         // parallèle à content.notes
    juce::String lastWritten;            // dernier contenu écrit par l'éditeur
    int selectedControl = -1;            // indice dans content.controls
    int laneController = rc::midi::sustain;

    double pixelsPerBeat = 64.0, scrollBeat = 0.0;
    float  noteHeight = 12.0f, scrollY = 0.0f;
    bool   firstLayout = true;
    double lastNoteLength = 0.25;

    // Glisser en cours
    Drag drag = Drag::none;
    int anchorNote = -1;
    double downBeat = 0.0;
    int downPitch = 60;
    std::vector<rc::midi::Note> originalNotes;
    juce::Rectangle<float> lasso;
    std::vector<char> selectionBeforeLasso;
    float lastVelocityX = 0.0f;

    // Aperçu sonore
    int previewPitch = -1;
    float lastPlayheadX = -1.0f;

    // Composants
    juce::Label titleLabel, gridLabel, velocityLabel, laneLabel;
    juce::ComboBox gridBox, controllerBox;
    juce::Slider velocitySlider;
    juce::TextButton quantizeButton, zoomOutButton, zoomInButton;
    juce::ScrollBar hScroll { false }, vScroll { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiEditor)
};

//==============================================================================
/** Fenêtre de l'éditeur MIDI (une seule à la fois, réutilisée d'un clip à l'autre). */
class MidiEditorWindow : public juce::DocumentWindow
{
public:
    MidiEditorWindow (ShowEngine&, const juce::String& songId, const juce::String& clipId);
    ~MidiEditorWindow() override;

    void showClip (const juce::String& songId, const juce::String& clipId);
    juce::String getClipId() const;

    std::function<void()> onClose;
    void closeButtonPressed() override;

private:
    ShowEngine& engine;
};
