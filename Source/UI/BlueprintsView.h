#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../App/AppInfo.h"
#include "../Model/BlueprintLibrary.h"
#include "../Model/Identifiers.h"
#include "Strings.h"
#include "Icons.h"
#include "Dialogs.h"

/**
    Onglet Blueprints : la bibliothèque des modèles de nodes (hors projet).

    On y renomme et supprime les blueprints ; on les crée depuis le rack (sélection,
    clic droit › Enregistrer comme blueprint) et on les insère depuis le clic droit du rack.
*/
class BlueprintsView : public juce::Component,
                       private juce::ListBoxModel,
                       private juce::ChangeListener
{
public:
    BlueprintsView()
    {
        info.setText (ui::text ("Un blueprint est un groupe de nodes (plugins, modules, leurs réglages et les câbles qui les relient) "
                                "enregistré comme modèle. Dans le Rack : sélectionnez des nodes, clic droit › « Enregistrer comme "
                                "blueprint » ; pour l'insérer : clic droit sur le fond › section « Blueprints ». Ils sont rangés "
                                "hors des projets et servent dans tous."),
                      juce::dontSendNotification);
        info.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.7f));
        info.setJustificationType (juce::Justification::topLeft);

        list.setModel (this);
        list.setRowHeight (40);
        list.setColour (juce::ListBox::outlineColourId, findColour (juce::ListBox::outlineColourId).withAlpha (0.4f));
        list.setOutlineThickness (1);

        renameButton.setButtonText (ui::text ("Renommer…"));
        ui::icons::set (renameButton, "pencil");
        renameButton.onClick = [this] { renameSelected(); };

        deleteButton.setButtonText (ui::text ("Supprimer"));
        ui::icons::set (deleteButton, "trash");
        deleteButton.onClick = [this] { deleteSelected(); };

        folderButton.setButtonText (ui::text ("Ouvrir le dossier"));
        ui::icons::set (folderButton, "folder-open");
        folderButton.setTooltip (library->getFolder().getFullPathName());
        folderButton.onClick = []
        {
            auto folder = rc::BlueprintLibrary::getFolder();
            folder.createDirectory();
            folder.startAsProcess();
        };

        refreshButton.setButtonText (ui::text ("Actualiser"));
        ui::icons::set (refreshButton, "refresh-cw");
        refreshButton.setTooltip (ui::text ("Relit le dossier (blueprints copiés à la main)"));
        refreshButton.onClick = [this] { library->refresh(); };

        details.setReadOnly (true);
        details.setMultiLine (true);
        details.setCaretVisible (false);
        details.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        details.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);

        for (auto* c : std::initializer_list<juce::Component*> { &info, &list, &renameButton, &deleteButton,
                                                                  &folderButton, &refreshButton, &details })
            addAndMakeVisible (c);

        library->addChangeListener (this);
        updateButtons();
    }

    ~BlueprintsView() override
    {
        library->removeChangeListener (this);
    }

    void visibilityChanged() override
    {
        if (isVisible())
            library->refresh();   // fichiers ajoutés ou retirés hors de l'application
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        info.setBounds (area.removeFromTop (48));
        area.removeFromTop (8);

        auto buttons = area.removeFromBottom (30);
        area.removeFromBottom (8);
        renameButton.setBounds (buttons.removeFromLeft (110));
        buttons.removeFromLeft (8);
        deleteButton.setBounds (buttons.removeFromLeft (110));
        refreshButton.setBounds (buttons.removeFromRight (110));
        buttons.removeFromRight (8);
        folderButton.setBounds (buttons.removeFromRight (150));

        auto left = area.removeFromLeft (juce::jmin (480, area.getWidth() / 2));
        list.setBounds (left);
        area.removeFromLeft (16);
        details.setBounds (area);
    }

private:
    //==========================================================================
    int getNumRows() override   { return (int) library->getBlueprints().size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool isSelected) override
    {
        auto& all = library->getBlueprints();
        if (! juce::isPositiveAndBelow (row, (int) all.size()))
            return;

        auto& b = all[(size_t) row];

        if (isSelected)
            g.fillAll (findColour (juce::TextEditor::highlightColourId));

        g.setColour (findColour (juce::ListBox::textColourId));
        g.setFont (juce::Font (juce::FontOptions (15.0f)));
        g.drawText (b.name, 10, 3, w - 20, h / 2, juce::Justification::bottomLeft, true);

        auto summary = juce::String (b.numNodes) + (b.numNodes > 1 ? " nodes" : " node")
                     + ui::text (" · ") + juce::String (b.numConnections) + (b.numConnections > 1 ? ui::text (" câbles") : ui::text (" câble"))
                     + ui::text (" · ") + b.modified.formatted ("%d/%m/%Y %H:%M");

        g.setColour (findColour (juce::ListBox::textColourId).withAlpha (0.55f));
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText (summary, 10, h / 2, w - 20, h / 2 - 3, juce::Justification::topLeft, true);
    }

    void selectedRowsChanged (int) override
    {
        updateButtons();
        updateDetails();
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override   { renameSelected(); }

    void deleteKeyPressed (int) override                                    { deleteSelected(); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        // Garde la sélection sur le même fichier si possible
        list.updateContent();

        auto& all = library->getBlueprints();
        auto row = -1;
        for (int i = 0; i < (int) all.size(); ++i)
            if (all[(size_t) i].file == selectedFile)
                row = i;

        if (row >= 0)
            list.selectRow (row);
        else
            list.deselectAllRows();

        list.repaint();
        updateButtons();
        updateDetails();
    }

    //==========================================================================
    const rc::BlueprintLibrary::Blueprint* getSelected() const
    {
        auto row = list.getSelectedRow();
        auto& all = library->getBlueprints();
        return juce::isPositiveAndBelow (row, (int) all.size()) ? &all[(size_t) row] : nullptr;
    }

    void updateButtons()
    {
        auto* b = getSelected();
        selectedFile = b != nullptr ? b->file : juce::File();
        renameButton.setEnabled (b != nullptr);
        deleteButton.setEnabled (b != nullptr);
    }

    void updateDetails()
    {
        auto* b = getSelected();
        if (b == nullptr)
        {
            details.setText ({}, false);
            return;
        }

        auto tree = library->load (b->file);
        juce::String text;
        text << b->name << "\n\n";

        for (auto node : tree.getChildWithName (rc::ids::NODES))
        {
            auto isModule = node[rc::ids::type].toString() == "module";
            text << ui::text ("•  ") << node[rc::ids::name].toString()
                 << (isModule ? ui::text ("   (module)") : ui::text ("   (plugin)")) << "\n";
        }

        text << "\n" << ui::text ("Fichier : ") << b->file.getFullPathName();
        details.setText (text, false);
    }

    void renameSelected()
    {
        auto* b = getSelected();
        if (b == nullptr)
            return;

        auto file = b->file;
        ui::askForText (nameDialog, ui::text ("Renommer le blueprint"), b->name, [this, file] (const juce::String& name)
        {
            if (! library->rename (file, name))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                        ui::text ("Impossible de renommer le blueprint."));
        });
    }

    void deleteSelected()
    {
        auto* b = getSelected();
        if (b == nullptr)
            return;

        auto file = b->file;
        auto message = ui::text ("Supprimer « ") + b->name + ui::text (" » ? Les projets qui l'ont utilisé gardent leurs nodes.");

        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, ui::text ("Supprimer le blueprint"), message,
                                            ui::text ("Supprimer"), ui::text ("Annuler"), this,
                                            juce::ModalCallbackFunction::create (
                                                [safe = juce::Component::SafePointer<BlueprintsView> (this), file] (int result)
        {
            if (safe != nullptr && result == 1)
                safe->library->remove (file);
        }));
    }

    //==========================================================================
    juce::SharedResourcePointer<rc::BlueprintLibrary> library;

    juce::Label info;
    juce::ListBox list;
    juce::TextButton renameButton, deleteButton, folderButton, refreshButton;
    juce::TextEditor details;
    juce::File selectedFile;
    std::unique_ptr<juce::AlertWindow> nameDialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlueprintsView)
};
