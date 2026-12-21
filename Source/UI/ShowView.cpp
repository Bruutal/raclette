#include "ShowView.h"
#include "Strings.h"
#include "Theme.h"
#include "Icons.h"
#include "Dialogs.h"

using namespace rc;

namespace
{
    const juce::Colour playingColour = ui::theme::palette().play;

    void styleHeader (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions (18.0f).withStyle ("Bold")));
    }

    void paintPlayingMark (juce::Graphics& g, int height)
    {
        g.setColour (playingColour);
        g.fillRect (0, 2, 4, height - 4);
    }
}

//==============================================================================
class ShowView::LibraryModel : public juce::ListBoxModel
{
public:
    explicit LibraryModel (ShowView& v) : view (v) {}

    int getNumRows() override   { return view.show().getNumSongs(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        auto song = view.show().getSong (row);
        if (! song.isValid())
            return;

        if (selected)
            g.fillAll (view.findColour (juce::TextEditor::highlightColourId));

        if (view.engine.getPlayheadInfo().songIndex == row)
            paintPlayingMark (g, h);

        auto textColour = view.findColour (juce::ListBox::textColourId);
        auto inSetlist = view.show().findSetlistEntry (song.getId()) >= 0;

        g.setFont (juce::Font (juce::FontOptions (15.0f)));
        g.setColour (textColour.withAlpha (inSetlist ? 1.0f : 0.65f));
        g.drawText (song.getName(), 12, 0, w - 70, h, juce::Justification::centredLeft, true);

        g.setColour (textColour.withAlpha (0.55f));
        g.drawText (formatDuration (song.getLengthInSeconds()), w - 60, 0, 52, h, juce::Justification::centredRight);
    }

    void selectedRowsChanged (int row) override
    {
        if (auto song = view.show().getSong (row); song.isValid())
            view.selectSong (song.getId(), true);
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override
    {
        view.addSelectedSongToSetlist();
    }

private:
    ShowView& view;
};

//==============================================================================
class ShowView::SetlistModel : public juce::ListBoxModel
{
public:
    explicit SetlistModel (ShowView& v) : view (v) {}

    int getNumRows() override   { return view.show().getSetlistSize(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        auto& show = view.show();
        auto song = show.getSetlistSong (row);
        if (! song.isValid())
            return;

        if (selected)
            g.fillAll (view.findColour (juce::TextEditor::highlightColourId));

        if (row == view.engine.getCurrentSetlistEntry())
            paintPlayingMark (g, h);

        // Heure de passage depuis le début du set
        double start = 0.0;
        for (int i = 0; i < row; ++i)
            start += show.getSetlistSong (i).getLengthInSeconds();

        auto textColour = view.findColour (juce::ListBox::textColourId);
        auto font = juce::Font (juce::FontOptions (15.0f));
        g.setFont (font);

        // De droite à gauche : heure de passage, durée, action de fin, tempo, snapshot de début
        auto right = w - 8;

        g.setColour (textColour.withAlpha (0.45f));
        g.drawText (ui::text ("à ") + formatDuration (start), right - 60, 0, 60, h, juce::Justification::centredRight);
        right -= 60 + 4;

        g.setColour (textColour.withAlpha (0.85f));
        g.drawText (formatDuration (song.getLengthInSeconds()), right - 56, 0, 56, h, juce::Justification::centredRight);
        right -= 56 + 10;

        auto endAction = song.getEndAction();
        auto icon = endAction == EndAction::loop     ? "refresh-cw"
                  : endAction == EndAction::nextSong ? "arrow-right"
                                                     : "square";
        auto iconSize = 14.0f;
        ui::icons::draw (g, icon, { (float) right - iconSize, (h - iconSize) * 0.5f, iconSize, iconSize },
                         textColour.withAlpha (0.7f));
        right -= (int) iconSize + 12;

        auto measure = [&font] (const juce::String& s)
        {
            return juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font, s))) + 2;
        };

        auto nameLeft = 12;
        auto minNameWidth = 80;

        auto tempo = juce::String (song.getTempo(), song.getTempo() == std::floor (song.getTempo()) ? 0 : 1) + " BPM";
        auto tempoWidth = measure (tempo);

        if (right - tempoWidth - nameLeft >= minNameWidth)
        {
            g.setColour (textColour.withAlpha (0.6f));
            g.drawText (tempo, right - tempoWidth, 0, tempoWidth, h, juce::Justification::centredRight);
            right -= tempoWidth + 12;
        }

        if (auto index = show.indexOfSnapshot (song.getSnapshotId()); index >= 0)
        {
            auto name = show.getSnapshot (index).getName();
            auto nameWidth = juce::jmin (140, measure (name));
            auto iconWidth = (int) iconSize + 4;

            if (right - nameWidth - iconWidth - nameLeft >= minNameWidth)
            {
                g.setColour (textColour.withAlpha (0.6f));
                g.drawText (name, right - nameWidth, 0, nameWidth, h, juce::Justification::centredRight, true);
                ui::icons::draw (g, "camera", { (float) (right - nameWidth - iconWidth), (h - iconSize) * 0.5f, iconSize, iconSize },
                                 textColour.withAlpha (0.6f));
                right -= nameWidth + iconWidth + 12;
            }
        }

        g.setColour (textColour);
        g.drawText (juce::String (row + 1) + ".   " + song.getName(),
                    nameLeft, 0, right - nameLeft, h, juce::Justification::centredLeft, true);
    }

    void selectedRowsChanged (int row) override
    {
        if (auto song = view.show().getSetlistSong (row); song.isValid())
            view.selectSong (song.getId(), false);

        view.refreshButtons();
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        view.engine.goToSetlistEntry (row);
    }

private:
    ShowView& view;
};

//==============================================================================
class ShowView::PartsModel : public juce::ListBoxModel
{
public:
    explicit PartsModel (ShowView& v) : view (v) {}

    int getNumRows() override
    {
        auto song = view.selectedSong();
        return song.isValid() ? song.getNumParts() : 0;
    }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        auto song = view.selectedSong();
        auto part = song.getPart (row);
        if (! part.isValid())
            return;

        if (selected)
            g.fillAll (view.findColour (juce::TextEditor::highlightColourId));

        auto info = view.engine.getPlayheadInfo();

        if (info.songIndex == view.show().indexOfSong (song) && info.partIndex == row)
            paintPlayingMark (g, h);

        juce::String details;
        if (part.hasTempo())   details << (part.hasTempoRamp() ? ui::text ("↗ ") : juce::String())
                                       << juce::String (part.getTempo(), 1) << " BPM   ";
        if (part.hasTimeSig()) details << part.getNumerator() << "/" << part.getDenominator() << "   ";
        details << ui::text ("mes. ") << (part.getBar() + 1);

        // Les détails (à droite) prennent leur largeur réelle ; le nom a tout le reste
        auto font = juce::Font (juce::FontOptions (15.0f));
        auto detailsWidth = juce::jmin (w / 2, juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font, details))) + 2);
        auto nameWidth = w - 12 - 8 - detailsWidth - 12;

        auto textColour = view.findColour (juce::ListBox::textColourId);
        g.setFont (font);
        g.setColour (textColour);
        g.drawText (part.getName() + (part.isLoop() ? ui::text ("   ↻") : juce::String()),
                    12, 0, nameWidth, h, juce::Justification::centredLeft, true);

        g.setColour (textColour.withAlpha (0.6f));
        g.drawText (details, w - 8 - detailsWidth, 0, detailsWidth, h, juce::Justification::centredRight);
    }

    void selectedRowsChanged (int row) override
    {
        auto part = view.selectedSong().getPart (row);
        view.selectedPartId = part.isValid() ? part.getId() : juce::String();
        view.refreshPartEditor();
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        // Fonctionne aussi pour une chanson hors setlist (prévisualisation).
        auto song = view.selectedSong();
        auto part = song.getPart (row);

        if (part.isValid())
            view.engine.setPositionInSong (song, song.getTimeline().barToBeat (part.getBar()));
    }

private:
    ShowView& view;
};

//==============================================================================
ShowView::ShowView (ShowEngine& e) : engine (e)
{
    libraryModel = std::make_unique<LibraryModel> (*this);
    setlistModel = std::make_unique<SetlistModel> (*this);
    partsModel   = std::make_unique<PartsModel> (*this);

    // --- Bibliothèque -------------------------------------------------------------
    styleHeader (libraryHeader, ui::text ("Bibliothèque"));
    libraryList.setModel (libraryModel.get());
    libraryList.setRowHeight (30);

    createSongButton.setButtonText (ui::text ("Chanson"));
    ui::icons::set (createSongButton, "plus");
    deleteSongButton.setButtonText (ui::text ("Supprimer"));
    ui::icons::set (deleteSongButton, "trash");
    addToSetlistButton.setButtonText (ui::text ("Ajouter à la setlist"));
    ui::icons::set (addToSetlistButton, "arrow-right", true);

    createSongButton.onClick   = [this] { createSong(); };
    deleteSongButton.onClick   = [this] { deleteSong(); };
    addToSetlistButton.onClick = [this] { addSelectedSongToSetlist(); };

    // --- Setlist ------------------------------------------------------------------
    styleHeader (setlistHeader, "Setlist");
    setlistList.setModel (setlistModel.get());
    setlistList.setRowHeight (30);

    setlistBox.onChange = [this]
    {
        auto index = setlistBox.getSelectedId() - 1;
        if (index >= 0 && index != show().getActiveSetlistIndex())
            show().setActiveSetlist (index);   // le moteur repart au début de la nouvelle setlist
    };

    ui::icons::set (setlistMenuButton, "ellipsis");
    setlistMenuButton.onClick = [this] { showSetlistMenu(); };

    setlistTotal.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.75f));

    removeEntryButton.setButtonText (ui::text ("Retirer"));
    ui::icons::set (removeEntryButton, "list-minus");
    ui::icons::set (moveUpButton, "chevron-up");
    ui::icons::set (moveDownButton, "chevron-down");

    removeEntryButton.onClick = [this] { removeSelectedEntry(); };
    moveUpButton.onClick      = [this] { moveSelectedEntry (-1); };
    moveDownButton.onClick    = [this] { moveSelectedEntry (1); };

    // --- Chanson --------------------------------------------------------------
    styleHeader (songHeader, ui::text ("Chanson"));
    nameLabel.setText (ui::text ("Nom"), juce::dontSendNotification);
    tempoLabel.setText (ui::text ("Tempo de départ"), juce::dontSendNotification);
    sigLabel.setText (ui::text ("Signature de départ"), juce::dontSendNotification);
    lengthLabel.setText (ui::text ("Longueur (mesures)"), juce::dontSendNotification);
    endLabel.setText (ui::text ("En fin de chanson"), juce::dontSendNotification);

    nameEditor.onReturnKey = nameEditor.onFocusLost = [this]
    {
        auto song = selectedSong();
        if (song.isValid() && song.getName() != nameEditor.getText())
        {
            beginEdit();
            song.setName (nameEditor.getText());
        }
    };

    tempoSlider.setSliderStyle (juce::Slider::LinearBar);
    tempoSlider.setRange (20.0, 300.0, 0.1);
    tempoSlider.setNumDecimalPlacesToDisplay (1);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.onDragStart = [this] { beginEdit(); };
    tempoSlider.onValueChange = [this]
    {
        if (! tempoSlider.isMouseButtonDown())
            beginEdit();

        if (auto song = selectedSong(); song.isValid())
            song.setTempo (tempoSlider.getValue());
    };

    numeratorSlider.setSliderStyle (juce::Slider::IncDecButtons);
    numeratorSlider.setRange (1, 32, 1);
    numeratorSlider.onValueChange = [this]
    {
        if (auto song = selectedSong(); song.isValid())
        {
            beginEdit();
            song.setTimeSig ((int) numeratorSlider.getValue(), song.getDenominator());
        }
    };

    for (int d : { 1, 2, 4, 8, 16 })
        denominatorBox.addItem (juce::String (d), d);

    denominatorBox.onChange = [this]
    {
        if (auto song = selectedSong(); song.isValid() && denominatorBox.getSelectedId() > 0)
        {
            beginEdit();
            song.setTimeSig (song.getNumerator(), denominatorBox.getSelectedId());
        }
    };

    lengthSlider.setSliderStyle (juce::Slider::IncDecButtons);
    lengthSlider.setRange (1, 999, 1);
    lengthSlider.onValueChange = [this]
    {
        if (auto song = selectedSong(); song.isValid())
        {
            beginEdit();
            song.setLengthBars ((int) lengthSlider.getValue());
        }
    };

    endActionBox.addItem ("Stop", 1);
    endActionBox.addItem (ui::text ("Chanson suivante"), 2);
    endActionBox.addItem (ui::text ("Boucle"), 3);
    endActionBox.onChange = [this]
    {
        if (auto song = selectedSong(); song.isValid() && endActionBox.getSelectedId() > 0)
        {
            beginEdit();
            song.setEndAction ((EndAction) (endActionBox.getSelectedId() - 1));
        }
    };

    // Sortie de boucle : même liste pour la chanson et pour les parties.
    for (auto* box : { &songLoopExitBox, &partLoopExitBox })
    {
        box->addItem (ui::text ("Sortie immédiate"), 1);
        box->addItem (ui::text ("Terminer la boucle avant d'en sortir"), 2);
        box->setTooltip (ui::text ("Terminer la boucle : un appui sort (ou arrête) à la fin du tour, "
                                   "deux appuis en moins de 2 s (même source) tout de suite"));
    }

    songLoopExitLabel.setText (ui::text ("Sortie de la boucle"), juce::dontSendNotification);
    songLoopExitBox.onChange = [this]
    {
        if (auto song = selectedSong(); song.isValid() && songLoopExitBox.getSelectedId() > 0)
        {
            beginEdit();
            song.setLoopExit ((LoopExit) (songLoopExitBox.getSelectedId() - 1));
        }
    };

    partLoopToggle.setButtonText (ui::text ("Boucler la partie"));
    partLoopToggle.onClick = [this]
    {
        if (auto part = selectedPart(); part.isValid())
        {
            beginEdit();
            part.setLoop (partLoopToggle.getToggleState());
        }
    };

    partLoopExitBox.onChange = [this]
    {
        if (auto part = selectedPart(); part.isValid() && partLoopExitBox.getSelectedId() > 0)
        {
            beginEdit();
            part.setLoopExit ((LoopExit) (partLoopExitBox.getSelectedId() - 1));
        }
    };

    songSnapshotLabel.setText (ui::text ("Snapshot au début"), juce::dontSendNotification);
    songSnapshotBox.onChange = [this]
    {
        if (auto song = selectedSong(); song.isValid() && song.getSnapshotId() != snapshotIdFromBox (songSnapshotBox))
        {
            beginEdit();
            song.setSnapshotId (snapshotIdFromBox (songSnapshotBox));
        }
    };

    partSnapshotLabel.setText (ui::text ("Snapshot au début de la partie"), juce::dontSendNotification);
    partSnapshotBox.onChange = [this]
    {
        if (auto part = selectedPart(); part.isValid() && part.getSnapshotId() != snapshotIdFromBox (partSnapshotBox))
        {
            beginEdit();
            part.setSnapshotId (snapshotIdFromBox (partSnapshotBox));
        }
    };

    // --- Parties --------------------------------------------------------------
    styleHeader (partsHeader, ui::text ("Parties"));
    partsList.setModel (partsModel.get());
    partsList.setRowHeight (28);

    addPartButton.setButtonText (ui::text ("Partie"));
    ui::icons::set (addPartButton, "plus");
    removePartButton.setButtonText (ui::text ("Supprimer"));
    ui::icons::set (removePartButton, "trash");
    addPartButton.onClick    = [this] { addPart(); };
    removePartButton.onClick = [this] { removePart(); };

    partNameLabel.setText (ui::text ("Nom"), juce::dontSendNotification);
    partBarLabel.setText (ui::text ("Début (mesure)"), juce::dontSendNotification);

    partNameEditor.onReturnKey = partNameEditor.onFocusLost = [this]
    {
        auto part = selectedPart();
        if (part.isValid() && part.getName() != partNameEditor.getText())
        {
            beginEdit();
            part.setName (partNameEditor.getText());
        }
    };

    partBarSlider.setSliderStyle (juce::Slider::IncDecButtons);
    partBarSlider.setRange (1, 999, 1);
    partBarSlider.onValueChange = [this]
    {
        if (auto part = selectedPart(); part.isValid())
        {
            beginEdit();
            part.setBar ((int) partBarSlider.getValue() - 1);
        }
    };

    partTempoToggle.setButtonText (ui::text ("Tempo propre"));
    partTempoToggle.onClick = [this]
    {
        if (auto part = selectedPart(); part.isValid())
        {
            beginEdit();
            if (partTempoToggle.getToggleState())
                part.setTempo (selectedSong().getTempoAt (selectedSong().getTimeline().barToBeat (part.getBar())));
            else
                part.clearTempo();
        }
    };

    partTempoSlider.setSliderStyle (juce::Slider::LinearBar);
    partTempoSlider.setRange (20.0, 300.0, 0.1);
    partTempoSlider.setNumDecimalPlacesToDisplay (1);
    partTempoSlider.setTextValueSuffix (" BPM");
    partTempoSlider.onDragStart = [this] { beginEdit(); };
    partTempoSlider.onValueChange = [this]
    {
        if (! partTempoSlider.isMouseButtonDown())
            beginEdit();

        if (auto part = selectedPart(); part.isValid() && part.hasTempo())
            part.setTempo (partTempoSlider.getValue());
    };

    partRampToggle.setButtonText (ui::text ("Progressif jusqu'au tempo suivant"));
    partRampToggle.onClick = [this]
    {
        if (auto part = selectedPart(); part.isValid() && part.hasTempo())
        {
            beginEdit();
            part.setTempoRamp (partRampToggle.getToggleState());
        }
    };

    partSigToggle.setButtonText (ui::text ("Signature propre"));
    partSigToggle.onClick = [this]
    {
        if (auto part = selectedPart(); part.isValid())
        {
            beginEdit();
            if (partSigToggle.getToggleState())
            {
                auto current = selectedSong().getTimeline().timeSigAtBar (part.getBar());
                part.setTimeSig (current.numerator, current.denominator);
            }
            else
            {
                part.clearTimeSig();
            }
        }
    };

    partNumeratorSlider.setSliderStyle (juce::Slider::IncDecButtons);
    partNumeratorSlider.setRange (1, 32, 1);
    partNumeratorSlider.onValueChange = [this]
    {
        if (auto part = selectedPart(); part.isValid() && part.hasTimeSig())
        {
            beginEdit();
            part.setTimeSig ((int) partNumeratorSlider.getValue(), part.getDenominator());
        }
    };

    for (int d : { 1, 2, 4, 8, 16 })
        partDenominatorBox.addItem (juce::String (d), d);

    partDenominatorBox.onChange = [this]
    {
        if (auto part = selectedPart(); part.isValid() && part.hasTimeSig() && partDenominatorBox.getSelectedId() > 0)
        {
            beginEdit();
            part.setTimeSig (part.getNumerator(), partDenominatorBox.getSelectedId());
        }
    };

    for (auto* c : std::initializer_list<juce::Component*> {
             &libraryHeader, &libraryList, &createSongButton, &deleteSongButton, &addToSetlistButton,
             &setlistHeader, &setlistBox, &setlistMenuButton, &setlistTotal, &setlistList,
             &removeEntryButton, &moveUpButton, &moveDownButton,
             &songHeader, &nameLabel, &tempoLabel, &sigLabel, &lengthLabel, &endLabel,
             &nameEditor, &tempoSlider, &numeratorSlider, &denominatorBox, &lengthSlider, &endActionBox,
             &partsHeader, &partsList, &addPartButton, &removePartButton,
             &partNameLabel, &partBarLabel, &partNameEditor, &partBarSlider,
             &partTempoToggle, &partTempoSlider, &partRampToggle, &partSigToggle,
             &partNumeratorSlider, &partDenominatorBox,
             &songSnapshotLabel, &songSnapshotBox, &partSnapshotLabel, &partSnapshotBox,
             &songLoopExitLabel, &songLoopExitBox, &partLoopToggle, &partLoopExitBox })
        addAndMakeVisible (c);

    // Les boutons ne gardent pas le focus : sinon la barre d'espace,
    // qui lance la lecture, re-cliquerait le dernier bouton utilisé.
    for (auto* b : std::initializer_list<juce::Button*> {
             &createSongButton, &deleteSongButton, &addToSetlistButton, &setlistMenuButton,
             &removeEntryButton, &moveUpButton, &moveDownButton,
             &addPartButton, &removePartButton, &partTempoToggle, &partRampToggle, &partSigToggle,
             &partLoopToggle })
        b->setWantsKeyboardFocus (false);

    engine.addChangeListener (this);
    attachToShow();
    startTimerHz (10);
}

ShowView::~ShowView()
{
    engine.removeChangeListener (this);
    listenedState.removeListener (this);
    libraryList.setModel (nullptr);
    setlistList.setModel (nullptr);
    partsList.setModel (nullptr);
}

//==============================================================================
void ShowView::attachToShow()
{
    listenedState.removeListener (this);
    listenedState = show().getState();
    listenedState.addListener (this);

    selectedSongId = {};
    selectedPartId = {};
    libraryList.deselectAllRows();
    setlistList.deselectAllRows();
    refreshAll();
}

void ShowView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Show remplacé (nouveau / ouverture) ou enregistré.
    if (listenedState != show().getState())
        attachToShow();
}

Song ShowView::selectedSong()
{
    return show().getSongById (selectedSongId);
}

Part ShowView::selectedPart()
{
    auto song = selectedSong();
    return song.isValid() ? song.getPart (song.indexOfPart (selectedPartId)) : Part();
}

void ShowView::selectSong (const juce::String& songId, bool fromLibrary)
{
    // Une seule liste porte la sélection à la fois : celle d'où vient la chanson éditée.
    if (fromLibrary)
        setlistList.deselectAllRows();
    else
        libraryList.deselectAllRows();

    if (songId != selectedSongId)
    {
        selectedSongId = songId;
        selectedPartId = {};
    }

    engine.setFocusedSong (selectedSong());   // la timeline affiche cette chanson
    refreshButtons();
    refreshSongEditor();
    refreshPartsList();
}

void ShowView::refreshAll()
{
    libraryList.updateContent();
    setlistList.updateContent();
    refreshSetlistHeader();

    // Chanson sélectionnée supprimée, ou rien de sélectionné : on prend la première disponible.
    if (! selectedSong().isValid())
    {
        if (show().getSetlistSize() > 0)
            setlistList.selectRow (0);
        else if (show().getNumSongs() > 0)
            libraryList.selectRow (0);
        else
            selectSong ({}, true);
    }

    refreshButtons();
    refreshSongEditor();
    refreshPartsList();
    libraryList.repaint();
    setlistList.repaint();
}

void ShowView::refreshSetlistHeader()
{
    setlistBox.clear (juce::dontSendNotification);

    for (int i = 0; i < show().getNumSetlists(); ++i)
        setlistBox.addItem (show().getSetlist (i).getName(), i + 1);

    setlistBox.setSelectedId (show().getActiveSetlistIndex() + 1, juce::dontSendNotification);

    auto count = show().getSetlistSize();
    bool hasLoop = false;

    for (int i = 0; i < count; ++i)
        hasLoop = hasLoop || show().getSetlistSong (i).getEndAction() == EndAction::loop;

    auto text = juce::String (count) + (count > 1 ? ui::text (" chansons") : ui::text (" chanson"))
              + ui::text ("   ·   durée totale ") + formatDuration (show().getSetlistDuration());

    if (hasLoop)
        text << ui::text ("   (boucles ↻ comptées une fois)");

    setlistTotal.setText (text, juce::dontSendNotification);
}

void ShowView::refreshButtons()
{
    auto hasSong = selectedSong().isValid();
    auto entry = setlistList.getSelectedRow();

    deleteSongButton.setEnabled (hasSong);
    addToSetlistButton.setEnabled (hasSong);
    removeEntryButton.setEnabled (entry >= 0);
    moveUpButton.setEnabled (entry > 0);
    moveDownButton.setEnabled (entry >= 0 && entry + 1 < show().getSetlistSize());
}

void ShowView::refreshSongEditor()
{
    auto song = selectedSong();
    bool valid = song.isValid();

    for (auto* c : std::initializer_list<juce::Component*> {
             &nameEditor, &tempoSlider, &numeratorSlider, &denominatorBox, &lengthSlider, &endActionBox,
             &addPartButton, &songSnapshotBox, &songLoopExitBox })
        c->setEnabled (valid);

    if (! valid)
        return;

    if (! nameEditor.hasKeyboardFocus (true))
        nameEditor.setText (song.getName(), juce::dontSendNotification);

    tempoSlider.setValue (song.getTempo(), juce::dontSendNotification);
    numeratorSlider.setValue (song.getNumerator(), juce::dontSendNotification);
    denominatorBox.setSelectedId (song.getDenominator(), juce::dontSendNotification);
    lengthSlider.setValue (song.getLengthBars(), juce::dontSendNotification);
    endActionBox.setSelectedId ((int) song.getEndAction() + 1, juce::dontSendNotification);
    songLoopExitBox.setSelectedId ((int) song.getLoopExit() + 1, juce::dontSendNotification);
    songLoopExitBox.setEnabled (song.getEndAction() == EndAction::loop);
    fillSnapshotBox (songSnapshotBox, song.getSnapshotId());
}

void ShowView::refreshPartsList()
{
    partsList.updateContent();

    // Les parties sont retriées quand on change leur mesure :
    // on retrouve la sélection par identifiant, pas par indice.
    auto song = selectedSong();
    auto index = song.isValid() ? song.indexOfPart (selectedPartId) : -1;

    if (index >= 0)
        partsList.selectRow (index);
    else
        partsList.deselectAllRows();

    partsList.repaint();
    refreshPartEditor();
}

void ShowView::refreshPartEditor()
{
    auto part = selectedPart();
    bool valid = part.isValid();

    for (auto* c : std::initializer_list<juce::Component*> {
             &partNameEditor, &partBarSlider, &removePartButton, &partTempoToggle, &partSigToggle, &partSnapshotBox,
             &partLoopToggle })
        c->setEnabled (valid);

    partLoopExitBox.setEnabled (valid && part.isLoop());

    partTempoSlider.setEnabled (valid && part.hasTempo());
    partRampToggle.setEnabled (valid && part.hasTempo());
    partNumeratorSlider.setEnabled (valid && part.hasTimeSig());
    partDenominatorBox.setEnabled (valid && part.hasTimeSig());

    if (! valid)
        return;

    if (! partNameEditor.hasKeyboardFocus (true))
        partNameEditor.setText (part.getName(), juce::dontSendNotification);

    auto song = selectedSong();
    partBarSlider.setRange (1, juce::jmax (1, song.getLengthBars()), 1);
    partBarSlider.setValue (part.getBar() + 1, juce::dontSendNotification);

    // Sans valeur propre, on affiche (grisée) la valeur héritée.
    auto timeline = song.getTimeline();
    auto sig = timeline.timeSigAtBar (part.getBar());

    partTempoToggle.setToggleState (part.hasTempo(), juce::dontSendNotification);
    partRampToggle.setToggleState (part.hasTempoRamp(), juce::dontSendNotification);
    partTempoSlider.setValue (song.getTempoAt (timeline.barToBeat (part.getBar())), juce::dontSendNotification);

    fillSnapshotBox (partSnapshotBox, part.getSnapshotId());
    partLoopToggle.setToggleState (part.isLoop(), juce::dontSendNotification);
    partLoopExitBox.setSelectedId ((int) part.getLoopExit() + 1, juce::dontSendNotification);
    partSigToggle.setToggleState (part.hasTimeSig(), juce::dontSendNotification);
    partNumeratorSlider.setValue (sig.numerator, juce::dontSendNotification);
    partDenominatorBox.setSelectedId (sig.denominator, juce::dontSendNotification);
}

void ShowView::timerCallback()
{
    // Indicateurs verts : chanson et partie en cours de lecture.
    auto info = engine.getPlayheadInfo();

    if (info.setlistEntry != lastPlayingEntry || info.partIndex != lastPlayingPart || info.songIndex != lastPlayingSong)
    {
        lastPlayingEntry = info.setlistEntry;
        lastPlayingPart  = info.partIndex;
        lastPlayingSong  = info.songIndex;
        libraryList.repaint();
        setlistList.repaint();
        partsList.repaint();
    }
}

void ShowView::fillSnapshotBox (juce::ComboBox& box, const juce::String& currentSnapshotId)
{
    box.clear (juce::dontSendNotification);
    box.addItem (ui::text ("(aucun)"), 1);

    for (int i = 0; i < show().getNumSnapshots(); ++i)
        box.addItem (show().getSnapshot (i).getName(), i + 2);

    auto index = show().indexOfSnapshot (currentSnapshotId);
    box.setSelectedId (index >= 0 ? index + 2 : 1, juce::dontSendNotification);
}

juce::String ShowView::snapshotIdFromBox (const juce::ComboBox& box)
{
    auto index = box.getSelectedId() - 2;
    return index >= 0 ? show().getSnapshot (index).getId() : juce::String();
}

//==============================================================================
// Bibliothèque
//==============================================================================
void ShowView::createSong()
{
    beginEdit();
    auto song = show().addSong (ui::text ("Nouvelle chanson"));
    song.addPart ("Intro", 0);

    libraryList.updateContent();
    libraryList.selectRow (show().indexOfSong (song));   // -> selectSong
    nameEditor.grabKeyboardFocus();
    nameEditor.selectAll();
}

void ShowView::deleteSong()
{
    auto song = selectedSong();
    if (! song.isValid())
        return;

    beginEdit();   // annulable avec Ctrl/Cmd+Z, y compris ses places dans les setlists
    show().removeSong (song);
    selectedSongId = {};
}

void ShowView::addSelectedSongToSetlist()
{
    auto song = selectedSong();
    if (! song.isValid())
        return;

    beginEdit();
    show().insertSetlistEntry (song.getId(), -1);
}

//==============================================================================
// Setlist
//==============================================================================
void ShowView::removeSelectedEntry()
{
    auto row = setlistList.getSelectedRow();
    if (row < 0)
        return;

    beginEdit();   // la chanson reste dans la bibliothèque
    show().removeSetlistEntry (row);
    setlistList.updateContent();

    if (show().getSetlistSize() > 0)
        setlistList.selectRow (juce::jmin (row, show().getSetlistSize() - 1));
}

void ShowView::moveSelectedEntry (int delta)
{
    auto row = setlistList.getSelectedRow();
    auto target = row + delta;

    if (row < 0 || ! juce::isPositiveAndBelow (target, show().getSetlistSize()))
        return;

    beginEdit();
    show().moveSetlistEntry (row, target);
    setlistList.updateContent();
    setlistList.selectRow (target);
}

void ShowView::showSetlistMenu()
{
    juce::PopupMenu menu;

    menu.addItem (ui::text ("Nouvelle setlist…"), [this]
    {
        askForName (ui::text ("Nouvelle setlist"), "Setlist " + juce::String (show().getNumSetlists() + 1),
                    [this] (const juce::String& name) { beginEdit(); show().addSetlist (name); });
    });

    menu.addItem (ui::text ("Renommer…"), [this]
    {
        askForName (ui::text ("Renommer la setlist"), show().getActiveSetlist().getName(),
                    [this] (const juce::String& name) { beginEdit(); show().getActiveSetlist().setName (name); });
    });

    menu.addItem (ui::text ("Dupliquer"), [this] { beginEdit(); show().duplicateSetlist (show().getActiveSetlist()); });
    menu.addSeparator();
    menu.addItem (ui::text ("Supprimer"), show().getNumSetlists() > 1,  false,
                  [this] { beginEdit(); show().removeSetlist (show().getActiveSetlist()); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&setlistMenuButton));
}

void ShowView::askForName (const juce::String& title, const juce::String& initial,
                           std::function<void (const juce::String&)> onOk)
{
    ui::askForText (nameDialog, title, initial, std::move (onOk));
}

//==============================================================================
// Parties
//==============================================================================
void ShowView::addPart()
{
    auto song = selectedSong();
    if (! song.isValid())
        return;

    auto bars = song.getPartBars();
    auto bar  = bars.empty() ? 0 : juce::jmin (bars.back() + 4, song.getLengthBars() - 1);

    beginEdit();
    selectedPartId = song.addPart (ui::text ("Nouvelle partie"), bar).getId();
    refreshPartsList();
    partNameEditor.grabKeyboardFocus();
    partNameEditor.selectAll();
}

void ShowView::removePart()
{
    auto song = selectedSong();
    auto index = song.isValid() ? song.indexOfPart (selectedPartId) : -1;
    if (index < 0)
        return;

    beginEdit();
    song.removePart (index);

    auto next = song.getPart (juce::jmin (index, song.getNumParts() - 1));
    selectedPartId = next.isValid() ? next.getId() : juce::String();
    refreshPartsList();
}

//==============================================================================
void ShowView::paint (juce::Graphics& g)
{
    g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));

    // Séparateurs verticaux entre les colonnes
    g.setColour (findColour (juce::ListBox::outlineColourId).withAlpha (0.5f));

    for (auto x : separatorX)
        g.fillRect (x, 12, 1, getHeight() - 24);
}

void ShowView::resized()
{
    auto area = getLocalBounds().reduced (16);
    auto w = area.getWidth();
    constexpr int gap = 24;

    auto libraryArea = area.removeFromLeft ((int) (w * 0.21f));
    separatorX[0] = area.getX() + gap / 2;
    area.removeFromLeft (gap);
    auto setlistArea = area.removeFromLeft ((int) (w * 0.29f));
    separatorX[1] = area.getX() + gap / 2;
    area.removeFromLeft (gap);
    auto songArea = area.removeFromLeft ((int) (w * 0.21f));
    separatorX[2] = area.getX() + gap / 2;
    area.removeFromLeft (gap);
    auto partsArea = area;

    // Bibliothèque
    libraryHeader.setBounds (libraryArea.removeFromTop (30));
    addToSetlistButton.setBounds (libraryArea.removeFromBottom (30));
    libraryArea.removeFromBottom (6);
    auto libraryButtons = libraryArea.removeFromBottom (30);
    libraryArea.removeFromBottom (8);
    libraryList.setBounds (libraryArea);

    deleteSongButton.setBounds (libraryButtons.removeFromRight (libraryButtons.getWidth() / 2 - 3));
    libraryButtons.removeFromRight (6);
    createSongButton.setBounds (libraryButtons);

    // Setlist
    auto setlistTop = setlistArea.removeFromTop (30);
    setlistHeader.setBounds (setlistTop.removeFromLeft (80));
    setlistMenuButton.setBounds (setlistTop.removeFromRight (32));
    setlistTop.removeFromRight (6);
    setlistBox.setBounds (setlistTop.reduced (0, 2));

    setlistArea.removeFromTop (4);
    setlistTotal.setBounds (setlistArea.removeFromTop (22));
    setlistArea.removeFromTop (4);

    auto setlistButtons = setlistArea.removeFromBottom (30);
    setlistArea.removeFromBottom (8);
    setlistList.setBounds (setlistArea);

    removeEntryButton.setBounds (setlistButtons.removeFromLeft (100));
    moveDownButton.setBounds (setlistButtons.removeFromRight (36));
    setlistButtons.removeFromRight (6);
    moveUpButton.setBounds (setlistButtons.removeFromRight (36));

    // Chanson : une ligne libellé + une ligne contrôle
    songHeader.setBounds (songArea.removeFromTop (30));

    auto row = [&songArea] (juce::Label& label, juce::Component& control)
    {
        songArea.removeFromTop (6);
        label.setBounds (songArea.removeFromTop (22));
        control.setBounds (songArea.removeFromTop (28));
    };

    row (nameLabel, nameEditor);
    row (tempoLabel, tempoSlider);

    songArea.removeFromTop (6);
    sigLabel.setBounds (songArea.removeFromTop (22));
    auto sigRow = songArea.removeFromTop (28);
    numeratorSlider.setBounds (sigRow.removeFromLeft (sigRow.getWidth() / 2 - 4));
    sigRow.removeFromLeft (8);
    denominatorBox.setBounds (sigRow);

    row (lengthLabel, lengthSlider);
    row (endLabel, endActionBox);
    row (songLoopExitLabel, songLoopExitBox);
    row (songSnapshotLabel, songSnapshotBox);

    // Parties
    partsHeader.setBounds (partsArea.removeFromTop (30));

    auto partEditor = partsArea.removeFromBottom (372);
    auto partButtons = partsArea.removeFromBottom (30);
    partsArea.removeFromBottom (8);
    partsList.setBounds (partsArea);

    addPartButton.setBounds (partButtons.removeFromLeft (100));  partButtons.removeFromLeft (6);
    removePartButton.setBounds (partButtons.removeFromLeft (100));

    partEditor.removeFromTop (8);
    partNameLabel.setBounds (partEditor.removeFromTop (22));
    partNameEditor.setBounds (partEditor.removeFromTop (28));
    partEditor.removeFromTop (4);
    partBarLabel.setBounds (partEditor.removeFromTop (22));
    partBarSlider.setBounds (partEditor.removeFromTop (28));

    partEditor.removeFromTop (8);
    partTempoToggle.setBounds (partEditor.removeFromTop (24));
    partTempoSlider.setBounds (partEditor.removeFromTop (28));
    partRampToggle.setBounds (partEditor.removeFromTop (24));

    partEditor.removeFromTop (8);
    partSigToggle.setBounds (partEditor.removeFromTop (24));
    auto partSigRow = partEditor.removeFromTop (28);
    partNumeratorSlider.setBounds (partSigRow.removeFromLeft (partSigRow.getWidth() / 2 - 4));
    partSigRow.removeFromLeft (8);
    partDenominatorBox.setBounds (partSigRow);

    partEditor.removeFromTop (8);
    partSnapshotLabel.setBounds (partEditor.removeFromTop (22));
    partSnapshotBox.setBounds (partEditor.removeFromTop (28));

    partEditor.removeFromTop (8);
    partLoopToggle.setBounds (partEditor.removeFromTop (24));
    partLoopExitBox.setBounds (partEditor.removeFromTop (28));
}
