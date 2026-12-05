#pragma once

#include "../Engine/ShowEngine.h"
#include "Dialogs.h"
#include "Theme.h"
#include "Icons.h"

/**
    Panneau Snapshots (dans l'onglet Rack).

      - « + Capturer » : nouveau snapshot avec les valeurs actuelles de tout le rack.
      - « Mettre à jour » : recapture le snapshot sélectionné.
      - Double-clic ou « Rappeler » : rappel immédiat (appliqué par le moteur audio).
      - Renommer, supprimer, réordonner (l'ordre donne le numéro de Program Change).
      - Rappel par Program Change : PC 0 = 1er snapshot (valeurs MIDI 0-127), sur un canal et un port au choix.

    Le snapshot rappelé en dernier est marqué en vert.
*/
class SnapshotsPanel : public juce::Component,
                       public juce::ListBoxModel,
                       private juce::ValueTree::Listener,
                       private juce::ChangeListener,
                       private juce::AsyncUpdater,
                       private juce::Timer
{
public:
    explicit SnapshotsPanel (ShowEngine& e) : engine (e)
    {
        title.setText ("Snapshots", juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (17.0f).withStyle ("Bold")));

        list.setModel (this);
        list.setRowHeight (28);

        captureButton.setButtonText (ui::text ("Capturer"));
        ui::icons::set (captureButton, "camera");
        updateButton.setButtonText (ui::text ("Mettre à jour"));
        ui::icons::set (updateButton, "refresh-cw");
        recallButton.setButtonText (ui::text ("Rappeler"));
        ui::icons::set (recallButton, "rotate-ccw");
        ui::icons::set (menuButton, "ellipsis");

        captureButton.onClick = [this]
        {
            auto& s = show();
            s.getUndoManager().beginNewTransaction();
            auto snapshot = s.addSnapshot ("Snapshot " + juce::String (s.getNumSnapshots() + 1));
            engine.captureSnapshot (snapshot);
            list.updateContent();
            list.selectRow (s.getNumSnapshots() - 1);
        };

        updateButton.onClick = [this]
        {
            if (auto snapshot = selected(); snapshot.isValid())
            {
                show().getUndoManager().beginNewTransaction();
                engine.captureSnapshot (snapshot);
            }
        };

        recallButton.onClick = [this]
        {
            if (list.getSelectedRow() >= 0)
                engine.recallSnapshot (list.getSelectedRow());
        };

        menuButton.onClick = [this] { showMenu(); };

        pcToggle.setButtonText (ui::text ("Rappel par Program Change"));
        pcToggle.onClick = [this] { applyPc(); };

        pcChannelBox.addItem (ui::text ("Tous canaux"), 1);
        for (int c = 1; c <= 16; ++c)
            pcChannelBox.addItem (ui::text ("Canal ") + juce::String (c), c + 1);
        pcChannelBox.onChange = [this] { applyPc(); };

        pcDeviceBox.onChange = [this] { applyPc(); };

        hint.setText (ui::text ("Seuls les paramètres cochés « Snap. » sont rappelés : cochez-les dans "
                                "« Paramètres et MIDI learn » de chaque node. PC 0 rappelle le 1er snapshot."),
                      juce::dontSendNotification);
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));
        hint.setFont (juce::Font (juce::FontOptions (12.0f)));

        for (auto* c : std::initializer_list<juce::Component*> {
                 &title, &list, &captureButton, &updateButton, &recallButton, &menuButton,
                 &pcToggle, &pcChannelBox, &pcDeviceBox, &hint })
            addAndMakeVisible (c);

        for (auto* b : std::initializer_list<juce::Button*> { &captureButton, &updateButton, &recallButton, &menuButton, &pcToggle })
            b->setWantsKeyboardFocus (false);

        engine.addChangeListener (this);
        attach();
        startTimerHz (10);
    }

    ~SnapshotsPanel() override
    {
        engine.removeChangeListener (this);
        listenedState.removeListener (this);
        list.setModel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.15f));
        g.setColour (findColour (juce::ListBox::outlineColourId).withAlpha (0.5f));
        g.fillRect (0, 0, 1, getHeight());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        title.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);

        auto pc = r.removeFromBottom (150);
        auto buttons2 = r.removeFromBottom (28);
        r.removeFromBottom (6);
        auto buttons1 = r.removeFromBottom (28);
        r.removeFromBottom (8);
        list.setBounds (r);

        captureButton.setBounds (buttons1.removeFromLeft (buttons1.getWidth() / 2 - 3));
        buttons1.removeFromLeft (6);
        updateButton.setBounds (buttons1);

        menuButton.setBounds (buttons2.removeFromRight (32));
        buttons2.removeFromRight (6);
        recallButton.setBounds (buttons2);

        pc.removeFromTop (10);
        pcToggle.setBounds (pc.removeFromTop (24));
        pc.removeFromTop (4);
        pcChannelBox.setBounds (pc.removeFromTop (26));
        pc.removeFromTop (4);
        pcDeviceBox.setBounds (pc.removeFromTop (26));
        pc.removeFromTop (6);
        hint.setBounds (pc);
    }

    // --- ListBoxModel -------------------------------------------------------------
    int getNumRows() override   { return show().getNumSnapshots(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selectedRow) override
    {
        auto snapshot = show().getSnapshot (row);
        if (! snapshot.isValid())
            return;

        if (selectedRow)
            g.fillAll (findColour (juce::TextEditor::highlightColourId));

        auto current = row == engine.getCurrentSnapshot();

        if (current)
        {
            g.setColour (ui::theme::palette().play);
            g.fillRect (0, 2, 4, h - 4);
        }

        auto text = findColour (juce::ListBox::textColourId);
        g.setColour (text.withAlpha (0.5f));
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText ("PC " + juce::String (row), w - 50, 0, 42, h, juce::Justification::centredRight);

        g.setColour (text);
        g.setFont (juce::Font (juce::FontOptions (15.0f).withStyle (current ? "Bold" : "Regular")));
        g.drawText (snapshot.getName(), 12, 0, w - 66, h, juce::Justification::centredLeft, true);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        engine.recallSnapshot (row);
    }

    void selectedRowsChanged (int) override
    {
        auto has = list.getSelectedRow() >= 0;
        updateButton.setEnabled (has);
        recallButton.setEnabled (has);
        menuButton.setEnabled (has);
    }

private:
    rc::Show& show()    { return engine.getShow(); }
    rc::Snapshot selected()   { return show().getSnapshot (list.getSelectedRow()); }

    void attach()
    {
        listenedState.removeListener (this);
        listenedState = show().getState();
        listenedState.addListener (this);
        refresh();
    }

    void refresh()
    {
        list.updateContent();
        list.repaint();
        selectedRowsChanged (0);

        pcToggle.setToggleState (show().isSnapshotPcEnabled(), juce::dontSendNotification);
        pcChannelBox.setSelectedId (show().getSnapshotPcChannel() + 1, juce::dontSendNotification);

        pcDeviceBox.clear (juce::dontSendNotification);
        pcDeviceBox.addItem (ui::text ("Tous les ports"), 1);
        for (auto& device : juce::MidiInput::getAvailableDevices())
            pcDeviceBox.addItem (device.name, pcDeviceBox.getNumItems() + 1);

        auto device = show().getSnapshotPcDevice();
        pcDeviceBox.setSelectedId (1, juce::dontSendNotification);

        if (device.isNotEmpty())
        {
            bool found = false;
            for (int i = 0; i < pcDeviceBox.getNumItems(); ++i)
                if (pcDeviceBox.getItemText (i) == device)
                {
                    pcDeviceBox.setSelectedItemIndex (i, juce::dontSendNotification);
                    found = true;
                }

            if (! found)
            {
                pcDeviceBox.addItem (device, pcDeviceBox.getNumItems() + 1);
                pcDeviceBox.setSelectedItemIndex (pcDeviceBox.getNumItems() - 1, juce::dontSendNotification);
            }
        }

        pcChannelBox.setEnabled (pcToggle.getToggleState());
        pcDeviceBox.setEnabled (pcToggle.getToggleState());
    }

    void applyPc()
    {
        auto device = pcDeviceBox.getSelectedId() <= 1 ? juce::String() : pcDeviceBox.getText();
        show().getUndoManager().beginNewTransaction();
        show().setSnapshotPc (pcToggle.getToggleState(), juce::jmax (0, pcChannelBox.getSelectedId() - 1), device);
    }

    void showMenu()
    {
        auto row = list.getSelectedRow();
        if (row < 0)
            return;

        juce::PopupMenu menu;
        menu.addItem (ui::text ("Renommer…"), [this, row] { rename (row); });
        menu.addItem (ui::text ("Monter"), row > 0, false, [this, row]
        {
            show().getUndoManager().beginNewTransaction();
            show().moveSnapshot (row, row - 1);
            list.selectRow (row - 1);
        });
        menu.addItem (ui::text ("Descendre"), row + 1 < show().getNumSnapshots(), false, [this, row]
        {
            show().getUndoManager().beginNewTransaction();
            show().moveSnapshot (row, row + 1);
            list.selectRow (row + 1);
        });
        menu.addSeparator();
        menu.addItem (ui::text ("Supprimer"), [this, row]
        {
            show().getUndoManager().beginNewTransaction();
            show().removeSnapshot (show().getSnapshot (row));
        });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton));
    }

    void rename (int row)
    {
        auto snapshot = show().getSnapshot (row);
        if (! snapshot.isValid())
            return;

        auto id = snapshot.getId();
        ui::askForText (nameDialog, ui::text ("Renommer le snapshot"), snapshot.getName(), [this, id] (const juce::String& name)
        {
            if (auto index = show().indexOfSnapshot (id); index >= 0)
            {
                show().getUndoManager().beginNewTransaction();
                show().getSnapshot (index).setName (name);
            }
        });
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (listenedState != show().getState())
            attach();
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override              { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override       { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override               { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override   { refresh(); }

    void timerCallback() override
    {
        // Indicateur du snapshot en cours (rappels par le moteur, le MIDI…)
        auto current = engine.getCurrentSnapshot();
        if (current != lastCurrent)
        {
            lastCurrent = current;
            list.repaint();
        }
    }

    ShowEngine& engine;
    juce::ValueTree listenedState;
    int lastCurrent = -2;

    juce::Label title, hint;
    juce::ListBox list;
    juce::TextButton captureButton, updateButton, recallButton, menuButton;
    juce::ToggleButton pcToggle;
    juce::ComboBox pcChannelBox, pcDeviceBox;
    std::unique_ptr<juce::AlertWindow> nameDialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnapshotsPanel)
};
