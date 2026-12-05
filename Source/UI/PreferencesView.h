#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../App/AppInfo.h"
#include "../Model/BlueprintLibrary.h"
#include "../Model/LiveLayout.h"
#include "Strings.h"
#include "Theme.h"

/**
    Fichier › Préférences… : où l'application range ses fichiers, le démarrage, l'apparence.

    Les choix sont écrits dans les réglages de l'application (app::settings()) et pris en
    compte tout de suite. Les fichiers déjà présents ne sont pas déplacés (sauf les blueprints,
    proposés à la copie).
*/
class PreferencesView : public juce::Component
{
public:
    PreferencesView()
    {
        projects = std::make_unique<FolderRow> (
            ui::text ("Shows (projets)"),
            ui::text ("Dossier proposé pour ouvrir et enregistrer les shows."),
            app::keys::projectsFolder, [] { return app::projectsFolder(); }, [] { return app::defaultProjectsFolder(); });

        recordingsNextToShow.setButtonText (ui::text ("Enregistrements à côté du show (dossier « <show> - Enregistrements »)"));
        recordingsNextToShow.setToggleState (app::recordingsNextToProject(), juce::dontSendNotification);
        recordingsNextToShow.onClick = [this]
        {
            if (auto* s = app::settings())
            {
                s->setValue (app::keys::recordingsNextToProject, recordingsNextToShow.getToggleState());
                s->saveIfNeeded();
            }
            updateRecordingsText();
        };

        recordings = std::make_unique<FolderRow> (
            ui::text ("Enregistrements"), juce::String(),
            app::keys::recordingsFolder, [] { return app::recordingsFolder(); }, [] { return app::defaultRecordingsFolder(); });

        samplesNextToShow.setButtonText (ui::text ("Samples à côté du show (dossier « <show> - Samples »)"));
        samplesNextToShow.setToggleState (app::samplesNextToProject(), juce::dontSendNotification);
        samplesNextToShow.onClick = [this]
        {
            if (auto* s = app::settings())
            {
                s->setValue (app::keys::samplesNextToProject, samplesNextToShow.getToggleState());
                s->saveIfNeeded();
            }
            updateSamplesText();
        };

        samples = std::make_unique<FolderRow> (
            "Samples", juce::String(),
            app::keys::samplesFolder, [] { return app::samplesFolder(); }, [] { return app::defaultSamplesFolder(); });

        blueprints = std::make_unique<FolderRow> (
            "Blueprints",
            ui::text ("Bibliothèque des blueprints, commune à tous les shows. Un dossier synchronisé "
                      "(Dropbox, OneDrive, iCloud…) permet de la partager entre plusieurs machines."),
            app::keys::blueprintsFolder, [] { return app::blueprintsFolder(); }, [] { return app::defaultBlueprintsFolder(); });

        blueprints->onChanged = [this] (const juce::File& before, const juce::File& after) { offerBlueprintCopy (before, after); };

        layouts = std::make_unique<FolderRow> (
            ui::text ("Layouts Live"),
            ui::text ("Layouts de la vue Live (Affichage › Layouts Live…), communs à tous les shows. Les fichiers "
                      "déjà présents ne sont pas déplacés."),
            app::keys::layoutsFolder, [] { return app::layoutsFolder(); }, [] { return app::defaultLayoutsFolder(); });

        layouts->onChanged = [this] (const juce::File&, const juce::File&) { layoutLibrary->refresh(); };

        reopenLastShow.setButtonText (ui::text ("Rouvrir le dernier show au démarrage"));
        reopenLastShow.setToggleState (app::reopenLastShow(), juce::dontSendNotification);
        reopenLastShow.onClick = [this]
        {
            if (auto* s = app::settings())
            {
                s->setValue (app::keys::reopenLastShow, reopenLastShow.getToggleState());
                s->saveIfNeeded();
            }
        };

        // Langue de l'interface : prise en compte au prochain démarrage
        languageLabel.setText (ui::text ("Langue"), juce::dontSendNotification);
        languageBox.addItem (ui::text ("Automatique (langue du système : ")
                               + (rc::i18n::systemLanguage() == "fr" ? juce::String::fromUTF8 ("Français") : juce::String ("English"))
                               + ")", 1);
        languageBox.addItem (juce::String::fromUTF8 ("Français"), 2);   // chaque langue sous son propre nom
        languageBox.addItem ("English", 3);

        {
            auto setting = app::settings() != nullptr ? app::settings()->getValue (rc::i18n::settingKey, "auto") : juce::String ("auto");
            languageBox.setSelectedId (setting == "fr" ? 2 : setting == "en" ? 3 : 1, juce::dontSendNotification);
            startLanguage = rc::i18n::current();
        }

        languageBox.onChange = [this]
        {
            auto id = languageBox.getSelectedId();
            auto setting = id == 2 ? juce::String ("fr") : id == 3 ? juce::String ("en") : juce::String ("auto");

            if (auto* s = app::settings())
            {
                s->setValue (rc::i18n::settingKey, setting);
                s->saveIfNeeded();
            }

            languageNote.setVisible (rc::i18n::resolve (setting) != startLanguage);
        };

        // Message bilingue : il doit être lisible quelle que soit la langue choisie
        languageNote.setText (juce::String::fromUTF8 ("Redémarrez l'application pour changer de langue.  ·  "
                                                      "Restart the application to change the language."),
                              juce::dontSendNotification);
        languageNote.setColour (juce::Label::textColourId, ui::theme::palette().warn);
        languageNote.setVisible (false);

        setupInfo (startupTitle, ui::text ("Démarrage"), true);
        setupInfo (appearanceTitle, ui::text ("Apparence"), true);

        // Couleur d'accent : sélection, valeurs, onglet actif. Appliquée tout de suite.
        accentLabel.setText (ui::text ("Couleur d'accent"), juce::dontSendNotification);
        accentButton.setTooltip (ui::text ("Couleur des sélections, des valeurs et de l'onglet actif"));
        accentButton.onClick = [this]
        {
            auto picker = std::make_unique<AccentPicker>();
            picker->onChange = [safe = juce::Component::SafePointer<PreferencesView> (this)]
            {
                if (safe != nullptr)
                    safe->updateAccentButton();
            };
            juce::CallOutBox::launchAsynchronously (std::move (picker), accentButton.getScreenBounds(), nullptr);
        };

        accentResetButton.setButtonText (ui::text ("Par défaut"));
        accentResetButton.onClick = [this]
        {
            ui::theme::setAccent (ui::theme::defaultAccent());
            saveSettings();
            updateAccentButton();
        };

        updateAccentButton();

        setupInfo (otherTitle, ui::text ("Autres emplacements (non réglables)"), true);
        setupInfo (otherText,
                   ui::text ("•  Médias rassemblés (Fichier › Rassembler les médias) : « <show> - Médias », à côté du show.\n"
                             "•  Réglages, liste des plugins scannés, raccourcis : ") + app::dataFolder().getFullPathName(),
                   false);

        openDataButton.setButtonText (ui::text ("Ouvrir le dossier des réglages"));
        openDataButton.onClick = [] { app::dataFolder().createDirectory(); app::dataFolder().startAsProcess(); };

        for (auto* c : std::initializer_list<juce::Component*> { projects.get(), recordings.get(), &recordingsNextToShow,
                                                                  samples.get(), &samplesNextToShow,
                                                                  blueprints.get(), layouts.get(), &startupTitle, &languageLabel, &languageBox,
                                                                  &reopenLastShow, &appearanceTitle, &accentLabel,
                                                                  &accentButton, &accentResetButton, &otherTitle, &otherText, &openDataButton })
            addAndMakeVisible (c);

        addChildComponent (languageNote);

        updateRecordingsText();
        updateSamplesText();
        setSize (780, 952);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);

        projects->setBounds (r.removeFromTop (FolderRow::preferredHeight));
        r.removeFromTop (14);
        recordings->setBounds (r.removeFromTop (FolderRow::preferredHeight));
        recordingsNextToShow.setBounds (r.removeFromTop (26));
        r.removeFromTop (14);
        samples->setBounds (r.removeFromTop (FolderRow::preferredHeight));
        samplesNextToShow.setBounds (r.removeFromTop (26));
        r.removeFromTop (14);
        blueprints->setBounds (r.removeFromTop (FolderRow::preferredHeight));
        r.removeFromTop (14);
        layouts->setBounds (r.removeFromTop (FolderRow::preferredHeight));
        r.removeFromTop (18);

        startupTitle.setBounds (r.removeFromTop (22));
        auto languageRow = r.removeFromTop (28);
        languageLabel.setBounds (languageRow.removeFromLeft (80));
        languageBox.setBounds (languageRow.removeFromLeft (320));
        r.removeFromTop (2);
        languageNote.setBounds (r.removeFromTop (22));
        reopenLastShow.setBounds (r.removeFromTop (26));
        r.removeFromTop (18);

        appearanceTitle.setBounds (r.removeFromTop (22));
        auto accentRow = r.removeFromTop (28);
        accentLabel.setBounds (accentRow.removeFromLeft (140));
        accentButton.setBounds (accentRow.removeFromLeft (120));
        accentRow.removeFromLeft (6);
        accentResetButton.setBounds (accentRow.removeFromLeft (100));
        r.removeFromTop (18);


        otherTitle.setBounds (r.removeFromTop (22));
        otherText.setBounds (r.removeFromTop (48));
        openDataButton.setBounds (r.removeFromTop (28).removeFromLeft (240));
    }

private:
    //==========================================================================
    /** Une ligne « dossier » : titre, explication, chemin, Choisir… / Ouvrir / Par défaut. */
    class FolderRow : public juce::Component
    {
    public:
        static constexpr int preferredHeight = 92;

        FolderRow (const juce::String& titleText, const juce::String& descriptionText, const char* settingKey,
                   std::function<juce::File()> currentFolder, std::function<juce::File()> defaultFolder)
            : key (settingKey), current (std::move (currentFolder)), fallback (std::move (defaultFolder))
        {
            title.setText (titleText, juce::dontSendNotification);
            title.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));

            description.setText (descriptionText, juce::dontSendNotification);
            description.setFont (juce::Font (juce::FontOptions (12.5f)));
            description.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));
            description.setJustificationType (juce::Justification::topLeft);

            path.setReadOnly (true);
            path.setCaretVisible (false);

            chooseButton.setButtonText (ui::text ("Choisir…"));
            chooseButton.onClick = [this] { choose(); };

            openButton.setButtonText (ui::text ("Ouvrir"));
            openButton.onClick = [this] { current().createDirectory(); current().startAsProcess(); };

            resetButton.setButtonText (ui::text ("Par défaut"));
            resetButton.onClick = [this] { setFolder ({}); };

            for (auto* c : std::initializer_list<juce::Component*> { &title, &description, &path, &chooseButton, &openButton, &resetButton })
                addAndMakeVisible (c);

            refresh();
        }

        void setDescription (const juce::String& text)   { description.setText (text, juce::dontSendNotification); }

        void refresh()
        {
            auto folder = current();
            auto isDefault = folder == fallback();
            path.setText (folder.getFullPathName() + (isDefault ? ui::text ("   (par défaut)") : juce::String()), false);
            path.setTooltip (folder.getFullPathName());
            resetButton.setEnabled (! isDefault);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            title.setBounds (r.removeFromTop (22));
            description.setBounds (r.removeFromTop (34));
            auto row = r.removeFromTop (28);
            resetButton.setBounds (row.removeFromRight (100));
            row.removeFromRight (6);
            openButton.setBounds (row.removeFromRight (80));
            row.removeFromRight (6);
            chooseButton.setBounds (row.removeFromRight (100));
            row.removeFromRight (8);
            path.setBounds (row);
        }

        /** Appelé après un changement : ancien dossier, nouveau dossier. */
        std::function<void (const juce::File&, const juce::File&)> onChanged;

    private:
        void choose()
        {
            chooser = std::make_unique<juce::FileChooser> (ui::text ("Choisir un dossier"), current());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safe = juce::Component::SafePointer<FolderRow> (this)] (const juce::FileChooser& fc)
            {
                if (safe != nullptr && fc.getResult() != juce::File())
                    safe->setFolder (fc.getResult());
            });
        }

        /** Dossier choisi ; vide : retour à l'emplacement par défaut. */
        void setFolder (const juce::File& folder)
        {
            auto before = current();

            if (auto* s = app::settings())
            {
                if (folder == juce::File() || folder == fallback())
                    s->removeValue (key);
                else
                    s->setValue (key, folder.getFullPathName());

                s->saveIfNeeded();
            }

            refresh();

            if (onChanged != nullptr && before != current())
                onChanged (before, current());
        }

        const char* key;
        std::function<juce::File()> current, fallback;

        juce::Label title, description;
        juce::TextEditor path;
        juce::TextButton chooseButton, openButton, resetButton;
        std::unique_ptr<juce::FileChooser> chooser;
    };

    //==========================================================================
    /** Choix de la couleur d'accent : quelques couleurs toutes prêtes et un sélecteur libre. */
    class AccentPicker : public juce::Component,
                         private juce::ChangeListener
    {
    public:
        AccentPicker()
        {
            selector.setCurrentColour (ui::theme::palette().accent, juce::dontSendNotification);
            selector.addChangeListener (this);
            addAndMakeVisible (selector);

            for (auto argb : { 0xffef7f2au, 0xffe5534bu, 0xffe0507au, 0xffa070e0u, 0xff4f8fe8u, 0xff2fb5c8u, 0xff4cbf73u, 0xffe6c040u })
            {
                auto* b = presets.add (new juce::TextButton());
                b->setColour (juce::TextButton::buttonColourId, juce::Colour (argb));
                b->onClick = [this, argb] { selector.setCurrentColour (juce::Colour (argb)); };
                addAndMakeVisible (b);
            }

            setSize (300, 330);
        }

        ~AccentPicker() override
        {
            selector.removeChangeListener (this);
            saveSettings();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (4);
            auto row = r.removeFromTop (28);
            auto width = row.getWidth() / presets.size();

            for (auto* b : presets)
                b->setBounds (row.removeFromLeft (width).reduced (2, 0));

            r.removeFromTop (6);
            selector.setBounds (r);
        }

        std::function<void()> onChange;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            ui::theme::setAccent (selector.getCurrentColour());

            if (onChange != nullptr)
                onChange();
        }

        juce::ColourSelector selector { juce::ColourSelector::showColourAtTop | juce::ColourSelector::showSliders
                                        | juce::ColourSelector::showColourspace | juce::ColourSelector::editableColour };
        juce::OwnedArray<juce::TextButton> presets;
    };

    static void saveSettings()
    {
        if (auto* s = app::settings())
            s->saveIfNeeded();
    }

    void updateAccentButton()
    {
        auto accent = ui::theme::palette().accent;
        accentButton.setColour (juce::TextButton::buttonColourId, accent);
        accentButton.setButtonText ("#" + accent.toDisplayString (false));
        accentResetButton.setEnabled (accent != ui::theme::defaultAccent());
    }

    //==========================================================================
    static void setupInfo (juce::Label& label, const juce::String& text, bool isTitle)
    {
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::topLeft);

        if (isTitle)
            label.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
        else
            label.setColour (juce::Label::textColourId, label.findColour (juce::Label::textColourId).withAlpha (0.7f));
    }

    void updateRecordingsText()
    {
        recordings->setDescription (recordingsNextToShow.getToggleState()
            ? ui::text ("Enregistrements des pistes et de l'enregistreur multipiste. Utilisé pour un show pas encore "
                        "enregistré ; sinon, ils vont à côté du show.")
            : ui::text ("Enregistrements des pistes et de l'enregistreur multipiste, pour tous les shows."));
    }

    void updateSamplesText()
    {
        samples->setDescription (samplesNextToShow.getToggleState()
            ? ui::text ("Samples déposés sur un Sample launcher (copiés ici). Utilisé pour un show pas encore "
                        "enregistré ; sinon, ils vont à côté du show.")
            : ui::text ("Samples déposés sur un Sample launcher (copiés ici), pour tous les shows."));
    }

    /** Nouveau dossier de blueprints : proposer d'y copier ceux de l'ancien. */
    void offerBlueprintCopy (const juce::File& before, const juce::File& after)
    {
        auto existing = before.findChildFiles (juce::File::findFiles, false, rc::BlueprintLibrary::filePattern());

        if (existing.isEmpty())
        {
            library->refresh();
            return;
        }

        auto message = ui::text ("Copier les ") + juce::String (existing.size())
                     + ui::text (" blueprints de l'ancien dossier dans le nouveau ?\n(L'ancien dossier reste intact.)");

        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Blueprints", message,
                                            ui::text ("Copier"), ui::text ("Ne pas copier"), this,
                                            juce::ModalCallbackFunction::create (
                                                [safe = juce::Component::SafePointer<PreferencesView> (this), existing, after] (int result)
        {
            if (result == 1)
            {
                after.createDirectory();

                for (auto& file : existing)
                    if (auto target = after.getChildFile (file.getFileName()); ! target.exists())
                        file.copyFileTo (target);
            }

            if (safe != nullptr)
                safe->library->refresh();
        }));
    }

    //==========================================================================
    juce::SharedResourcePointer<rc::BlueprintLibrary> library;   // relue quand son dossier change
    juce::SharedResourcePointer<rc::LiveLayoutLibrary> layoutLibrary;   // relue quand son dossier change

    std::unique_ptr<FolderRow> projects, recordings, samples, blueprints, layouts;
    juce::ToggleButton recordingsNextToShow, samplesNextToShow, reopenLastShow;
    juce::Label startupTitle, otherTitle, otherText, languageLabel, languageNote, appearanceTitle, accentLabel;
    juce::TextButton accentButton, accentResetButton;
    juce::ComboBox languageBox;
    juce::String startLanguage;   // langue en service (celle du démarrage)
    juce::TextButton openDataButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PreferencesView)
};
