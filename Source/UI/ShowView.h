#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/ShowEngine.h"

/**
    Onglet Show, en quatre colonnes :
      - Bibliothèque : toutes les chansons du projet. Double-clic ou « Ajouter
        à la setlist » pour l'insérer dans la setlist active.
      - Setlist : choix de la setlist active (nouvelle, renommer, dupliquer,
        supprimer), ordre de jeu, durée de chaque chanson, heure de passage
        et durée totale. Double-clic = aller à la chanson.
      - Chanson : réglages de la chanson sélectionnée (dans l'une ou l'autre liste).
      - Parties : parties de cette chanson (double-clic = y aller, même hors setlist).

    La chanson sélectionnée devient aussi celle affichée par la timeline.
    Toutes les modifications passent par le modèle (avec annulation).
*/
class ShowView : public juce::Component,
                 private juce::ChangeListener,
                 private juce::ValueTree::Listener,
                 private juce::AsyncUpdater,
                 private juce::Timer
{
public:
    explicit ShowView (ShowEngine&);
    ~ShowView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class LibraryModel;
    class SetlistModel;
    class PartsModel;

    ls::Show& show()                       { return engine.getShow(); }
    ls::Song  selectedSong();
    ls::Part  selectedPart();
    void beginEdit()                       { show().getUndoManager().beginNewTransaction(); }

    void selectSong (const juce::String& songId, bool fromLibrary);

    void attachToShow();
    void refreshAll();
    void refreshSetlistHeader();
    void refreshButtons();
    void refreshSongEditor();
    void refreshPartsList();
    void refreshPartEditor();

    // Bibliothèque
    void createSong();
    void deleteSong();
    void addSelectedSongToSetlist();

    // Setlist
    void removeSelectedEntry();
    void moveSelectedEntry (int delta);
    void showSetlistMenu();
    void askForName (const juce::String& title, const juce::String& initial,
                     std::function<void (const juce::String&)> onOk);

    // Parties
    void addPart();
    void removePart();

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override              { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override       { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override               { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override      { refreshAll(); }
    void timerCallback() override;

    ShowEngine&     engine;
    juce::ValueTree listenedState;
    juce::String    selectedSongId, selectedPartId;
    int lastPlayingEntry = -2, lastPlayingPart = -2, lastPlayingSong = -2;
    int separatorX[3] {};

    std::unique_ptr<LibraryModel> libraryModel;
    std::unique_ptr<SetlistModel> setlistModel;
    std::unique_ptr<PartsModel>   partsModel;

    // Bibliothèque
    juce::Label      libraryHeader;
    juce::ListBox    libraryList;
    juce::TextButton createSongButton, deleteSongButton, addToSetlistButton;

    // Setlist
    juce::Label      setlistHeader, setlistTotal;
    juce::ComboBox   setlistBox;
    juce::TextButton setlistMenuButton;
    juce::ListBox    setlistList;
    juce::TextButton removeEntryButton, moveUpButton, moveDownButton;
    std::unique_ptr<juce::AlertWindow> nameDialog;

    // Chanson
    juce::Label      songHeader;
    juce::Label      nameLabel, tempoLabel, sigLabel, lengthLabel, endLabel, songSnapshotLabel;
    juce::ComboBox   songSnapshotBox;
    juce::TextEditor nameEditor;
    juce::Slider     tempoSlider, numeratorSlider, lengthSlider;
    juce::ComboBox   denominatorBox, endActionBox;
    juce::Label      songLoopExitLabel;
    juce::ComboBox   songLoopExitBox;

    // Parties
    juce::Label      partsHeader;
    juce::ListBox    partsList;
    juce::TextButton addPartButton, removePartButton;
    juce::Label      partNameLabel, partBarLabel;
    juce::TextEditor partNameEditor;
    juce::Slider     partBarSlider;
    juce::ToggleButton partTempoToggle, partSigToggle, partRampToggle;
    juce::Slider     partTempoSlider, partNumeratorSlider;
    juce::ComboBox   partDenominatorBox;
    juce::Label      partSnapshotLabel;
    juce::ComboBox   partSnapshotBox;
    juce::ToggleButton partLoopToggle;
    juce::ComboBox   partLoopExitBox;

    void fillSnapshotBox (juce::ComboBox&, const juce::String& currentSnapshotId);
    juce::String snapshotIdFromBox (const juce::ComboBox&);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShowView)
};
