#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine/ShowEngine.h"
#include "../Engine/Modules.h"
#include "Strings.h"
#include "Theme.h"

/**
    Éditeur de l'enregistreur multipiste : la session en cours sur une timeline simple
    (une ligne par piste, rien ne se déplace), et sa relecture pour les séances de travail.

      ● Enregistrer     le paramètre du module (MIDI learn, snapshots… comme ailleurs)
      ▶ Relire / ■      relecture sur la sortie mono du module ; Espace, quand la fenêtre a le
                        focus (le projet, lui, ne démarre pas). Jamais pendant la lecture du
                        projet ni pendant l'enregistrement.
      Fermer l'enregistrement
                        arrête l'enregistrement et vide la timeline ; les fichiers restent sur
                        le disque, le prochain enregistrement repart dans de nouveaux fichiers.
      Dossier           recharge un ancien enregistrement pour le relire.
      Nom               nom du dossier : appliqué à la création de la session, ou à la fermeture
                        (le dossier est alors renommé). Doublon : nom_002, nom_003…
      Clic dans la timeline : position de relecture. Un potard de volume par piste audio.
      Pistes MIDI (une par entrée MIDI du module) : notes en orange ; rejouées sur les sorties
      MIDI du module pendant la relecture.
*/
class RecorderEditor : public juce::AudioProcessorEditor,
                       private juce::Timer
{
public:
    RecorderEditor (ShowEngine& e, rc::modules::RecorderModule& m)
        : AudioProcessorEditor (m), engine (e), module (m), nodeId (m.getNodeId()), thumbnailCache (32)
    {
        recordButton.setButtonText (ui::text ("● Enregistrer"));
        recordButton.setClickingTogglesState (true);
        recordButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().arm);
        recordAttachment = std::make_unique<juce::ButtonParameterAttachment> (m.getRecordParameter(), recordButton);

        playButton.onClick = [this] { togglePlay(); };

        resetButton.setButtonText (ui::text ("Fermer l'enregistrement"));
        resetButton.setTooltip (ui::text ("Arrête l'enregistrement et vide la timeline. Les fichiers restent sur le disque "
                                          "(dossier renommé d'après le champ Nom) ; le prochain enregistrement crée de "
                                          "nouveaux fichiers dans un nouveau dossier."));
        resetButton.onClick = [this]
        {
            thumbnails.clear();   // libère les fichiers avant un éventuel renommage du dossier
            engine.closeRecorder (nodeId, nameEditor.getText());
            thumbnailSignature = {};
            folderSignature = {};
            message = {};
            refresh();
        };

        // --- Dossier : relire un ancien enregistrement ---------------------------------
        folderLabel.setText (ui::text ("Dossier"), juce::dontSendNotification);
        folderBox.setTextWhenNothingSelected (ui::text ("Choisir un enregistrement à relire…"));
        folderBox.onChange = [this]
        {
            auto index = folderBox.getSelectedId() - 2;
            if (! juce::isPositiveAndBelow (index, folders.size()) || folders[index] == status.folder)
                return;

            thumbnails.clear();
            thumbnailSignature = {};

            message = engine.loadRecorderFolder (nodeId, folders[index])
                        ? juce::String()
                        : ui::text ("Impossible de charger ce dossier (enregistrement en cours ou aucun fichier lisible).");
            refresh();
        };

        // --- Nom du dossier ------------------------------------------------------------------
        nameLabel.setText (ui::text ("Nom"), juce::dontSendNotification);
        nameEditor.setTextToShowWhenEmpty (ui::text ("(nom + date par défaut)"), juce::Colours::white.withAlpha (0.35f));
        nameEditor.setText (engine.getShow().getRackNodeById (nodeId).state[rc::ids::recorderName].toString(), false);
        nameEditor.onTextChange = [this]
        {
            if (auto node = engine.getShow().getRackNodeById (nodeId); node.isValid())
                node.state.setProperty (rc::ids::recorderName, nameEditor.getText().trim(), nullptr);
        };
        nameEditor.onReturnKey = [this] { grabKeyboardFocus(); };
        nameEditor.setTooltip (ui::text ("Nom du dossier : utilisé à la création de la session, ou à « Fermer "
                                         "l'enregistrement » (renommage). Doublon : nom_002, nom_003…"));

        for (auto* c : std::initializer_list<juce::Component*> { &folderLabel, &folderBox, &nameLabel, &nameEditor })
            addAndMakeVisible (c);

        timeLabel.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));
        timeLabel.setJustificationType (juce::Justification::centred);
        statusLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
        statusLabel.setMinimumHorizontalScale (0.6f);

        for (auto* c : std::initializer_list<juce::Component*> { &recordButton, &playButton, &resetButton, &timeLabel, &statusLabel })
        {
            addAndMakeVisible (c);
            c->setWantsKeyboardFocus (false);
        }

        // Un potard de volume par piste
        for (int k = 0; k < module.getNumInputs(); ++k)
        {
            auto* knob = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxRight));
            knob->setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 18);
            knob->setWantsKeyboardFocus (false);
            knob->setDoubleClickReturnValue (true, 0.0);
            knobAttachments.add (new juce::SliderParameterAttachment (module.getVolumeParameter (k), *knob));
            addAndMakeVisible (knob);
        }

        setWantsKeyboardFocus (true);
        setSize (960, juce::jlimit (300, 900, 146 + (module.getNumInputs() + module.getNumMidiInputs()) * 46));
        setResizable (true, false);

        refresh();
        startTimerHz (20);
    }

    ~RecorderEditor() override
    {
        knobAttachments.clear();
        recordAttachment = nullptr;
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        ui::theme::paintPanel (g, getLocalBounds());

        auto lanes = lanesArea();
        auto ruler = rulerArea();
        auto rows = juce::jmax (1, status.names.size());
        auto rowHeight = (float) lanes.getHeight() / (float) rows;

        // Règle (minutes:secondes)
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (ruler);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));

        auto step = rulerStep();
        for (double t = 0.0; t <= visibleSeconds(); t += step)
        {
            auto x = secondsToX (t);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.fillRect (x, (float) ruler.getY() + 12.0f, 1.0f, (float) ruler.getHeight() - 12.0f);
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.fillRect (x, (float) lanes.getY(), 1.0f, (float) lanes.getHeight());
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.drawText (formatTime (t, false), juce::Rectangle<float> (x + 3.0f, (float) ruler.getY(), 60.0f, 12.0f),
                        juce::Justification::centredLeft);
        }

        // Pistes
        for (int k = 0; k < status.names.size(); ++k)
        {
            auto y = (float) lanes.getY() + rowHeight * (float) k;
            auto row = juce::Rectangle<float> ((float) lanes.getX(), y, (float) lanes.getWidth(), rowHeight);

            g.setColour (juce::Colours::white.withAlpha (k % 2 == 0 ? 0.03f : 0.015f));
            g.fillRect (row);

            // Nom, dans l'en-tête
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText (status.names[k], juce::Rectangle<float> (10.0f, y, (float) headerWidth - 110.0f, rowHeight),
                        juce::Justification::centredLeft, true);

            auto seconds = k < (int) status.seconds.size() ? status.seconds[(size_t) k] : 0.0;
            if (seconds <= 0.0)
                continue;

            auto clip = row.withRight (secondsToX (seconds)).reduced (0.0f, 3.0f);

            if (k >= status.numAudioTracks)
            {
                // Piste MIDI : un trait par note
                g.setColour (ui::theme::palette().warn.withAlpha (status.recording ? 0.30f : 0.22f));
                g.fillRoundedRectangle (clip, 3.0f);

                auto midiIndex = (size_t) (k - status.numAudioTracks);
                g.setColour (ui::theme::palette().warn);

                if (midiIndex < status.midiNotes.size())
                    for (auto t : status.midiNotes[midiIndex])
                        g.fillRect (secondsToX (t), clip.getY() + 3.0f, 1.5f, clip.getHeight() - 6.0f);

                continue;
            }


            if (status.recording)
            {
                // En cours : la longueur grandit (pas de forme d'onde tant que le fichier s'écrit)
                g.setColour (ui::theme::palette().arm.withAlpha (0.45f));
                g.fillRoundedRectangle (clip, 3.0f);
            }
            else
            {
                g.setColour (juce::Colour (0xff3d7ab8).withAlpha (0.35f));
                g.fillRoundedRectangle (clip, 3.0f);

                if (auto* thumbnail = k < thumbnails.size() ? thumbnails[k] : nullptr)
                {
                    g.setColour (juce::Colour (0xff90caf9));
                    thumbnail->drawChannels (g, clip.toNearestInt(), 0.0, seconds, 1.0f);
                }
            }
        }

        // Tête de relecture
        if (status.hasSession)
        {
            auto x = secondsToX (status.positionSeconds);
            g.setColour (ui::theme::palette().stop);
            g.fillRect (x - 1.0f, (float) ruler.getY(), 2.0f, (float) (lanes.getBottom() - ruler.getY()));
        }
        else
        {
            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.setFont (juce::Font (juce::FontOptions (14.0f)));
            g.drawText (ui::text ("Aucune session : « ● Enregistrer » pour commencer."), lanes, juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto top = r.removeFromTop (30);

        recordButton.setBounds (top.removeFromLeft (130));  top.removeFromLeft (6);
        playButton.setBounds (top.removeFromLeft (110));    top.removeFromLeft (6);
        resetButton.setBounds (top.removeFromLeft (180));   top.removeFromLeft (12);
        timeLabel.setBounds (top.removeFromLeft (170));     top.removeFromLeft (12);
        statusLabel.setBounds (top);

        r.removeFromTop (6);
        auto second = r.removeFromTop (28);
        folderLabel.setBounds (second.removeFromLeft (60));
        folderBox.setBounds (second.removeFromLeft (juce::jmin (420, second.getWidth() / 2)));
        second.removeFromLeft (16);
        nameLabel.setBounds (second.removeFromLeft (44));
        nameEditor.setBounds (second.removeFromLeft (juce::jmin (260, second.getWidth())));

        // Un potard par ligne (les pistes en plus d'un dossier chargé restent à 0 dB)
        auto lanes = lanesArea();
        auto rows = juce::jmax (1, status.names.size());
        auto rowHeight = lanes.getHeight() / rows;

        for (int k = 0; k < knobs.size(); ++k)
        {
            knobs[k]->setVisible (k < status.numAudioTracks);
            knobs[k]->setBounds (headerWidth - 104, lanes.getY() + k * rowHeight, 100, juce::jmin (rowHeight, 40));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();   // Espace : relecture

        auto area = lanesArea().getUnion (rulerArea());
        if (area.contains (e.getPosition()) && status.hasSession)
            seekTo (e.position.x);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (lanesArea().getUnion (rulerArea()).contains (e.getMouseDownPosition()) && status.hasSession)
            seekTo (e.position.x);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::spaceKey)
        {
            togglePlay();
            return true;   // ne remonte pas au raccourci du projet
        }

        return false;
    }

private:
    static constexpr int headerWidth = 230;

    juce::Rectangle<int> rulerArea() const   { return { headerWidth, 86, juce::jmax (0, getWidth() - headerWidth - 10), 22 }; }
    juce::Rectangle<int> lanesArea() const   { return { headerWidth, 110, juce::jmax (0, getWidth() - headerWidth - 10), juce::jmax (0, getHeight() - 120) }; }

    double visibleSeconds() const            { return juce::jmax (10.0, status.lengthSeconds * 1.05); }

    float secondsToX (double seconds) const
    {
        auto lanes = lanesArea();
        return (float) lanes.getX() + (float) (seconds / visibleSeconds()) * (float) lanes.getWidth();
    }

    double rulerStep() const
    {
        // Une graduation tous les ~80 pixels, sur une valeur ronde
        static const double steps[] = { 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600 };
        auto pixelsPerSecond = (double) lanesArea().getWidth() / visibleSeconds();

        for (auto s : steps)
            if (s * pixelsPerSecond >= 80.0)
                return s;

        return 3600.0;
    }

    static juce::String formatTime (double seconds, bool tenths)
    {
        auto total = juce::jmax (0.0, seconds);
        auto minutes = (int) (total / 60.0);
        auto rest = total - minutes * 60.0;

        auto text = juce::String (minutes) + ":" + juce::String ((int) rest).paddedLeft ('0', 2);
        if (tenths)
            text << "." << juce::String ((int) ((rest - std::floor (rest)) * 10.0));
        return text;
    }

    void seekTo (float x)
    {
        auto lanes = lanesArea();
        auto seconds = juce::jlimit (0.0, status.lengthSeconds,
                                     (double) (x - (float) lanes.getX()) / (double) juce::jmax (1, lanes.getWidth()) * visibleSeconds());
        engine.seekRecorder (nodeId, seconds);
        refresh();
    }

    void togglePlay()
    {
        if (status.replaying)
        {
            engine.setRecorderReplay (nodeId, false);
            message = {};
        }
        else if (! engine.setRecorderReplay (nodeId, true))
        {
            message = engine.isPlaying()    ? ui::text ("Le projet est en lecture : arrêtez-le pour relire.")
                    : status.recording      ? ui::text ("Enregistrement en cours : arrêtez-le pour relire.")
                    : ! status.hasSession   ? ui::text ("Rien à relire.")
                                            : ui::text ("Relecture impossible.");
        }
        else
        {
            message = {};
        }

        refresh();
    }

    void refresh()
    {
        auto previousRows = status.names.size();
        auto previousAudio = status.numAudioTracks;
        status = engine.getRecorderStatus (nodeId);

        if (status.names.size() != previousRows || status.numAudioTracks != previousAudio)
            resized();   // un dossier chargé n'a pas forcément autant de pistes que d'entrées

        refreshFolders();

        playButton.setButtonText (status.replaying ? ui::text ("■ Arrêt") : ui::text ("▶ Relire"));
        playButton.setEnabled (status.hasSession && ! status.recording);
        resetButton.setEnabled (status.hasSession);

        timeLabel.setText (formatTime (status.positionSeconds, true) + " / " + formatTime (status.lengthSeconds, false),
                           juce::dontSendNotification);

        auto text = message.isNotEmpty() ? message
                  : status.recording     ? ui::text ("Enregistrement…   ") + status.folder.getFullPathName()
                  : status.loaded        ? ui::text ("Relecture d'un ancien enregistrement : ") + status.folder.getFileName()
                  : status.hasSession    ? status.folder.getFullPathName()
                                         : juce::String();
        folderBox.setEnabled (! status.recording);
        statusLabel.setText (text, juce::dontSendNotification);
        statusLabel.setTooltip (status.folder.getFullPathName());

        // Formes d'onde : rechargées quand les fichiers ont changé (à chaque arrêt de l'enregistrement)
        if (! status.recording)
        {
            juce::String signature;
            for (auto s : status.seconds)
                signature << juce::String (s, 3) << ";";

            if (signature != thumbnailSignature)
            {
                thumbnailSignature = signature;
                thumbnails.clear();

                for (size_t k = 0; k < status.files.size() && k < (size_t) status.numAudioTracks; ++k)
                {
                    auto* thumbnail = thumbnails.add (new juce::AudioThumbnail (256, engine.getFormatManager(), thumbnailCache));
                    if (status.files[k].existsAsFile() && status.seconds[k] > 0.0)
                        thumbnail->setSource (new juce::FileInputSource (status.files[k]));
                }
            }
        }

        repaint();
    }

    /** Liste des dossiers : relue toutes les deux secondes (pas pendant que la liste est ouverte). */
    void refreshFolders()
    {
        if (folderBox.isPopupActive())
            return;

        if (++folderTicks % 40 == 1 || folderSignature.isEmpty())
        {
            folders = engine.getRecorderFolders();

            juce::String signature ("|");
            for (auto& f : folders)
                signature << f.getFullPathName() << "|";

            if (signature != folderSignature)
            {
                folderSignature = signature;
                folderBox.clear (juce::dontSendNotification);

                for (int i = 0; i < folders.size(); ++i)
                    folderBox.addItem (folders[i].getFileName() + "   (" + folders[i].getLastModificationTime().formatted ("%d/%m/%Y %H:%M") + ")",
                                       i + 2);
            }
        }

        // La sélection suit la session affichée
        auto selected = 0;
        for (int i = 0; i < folders.size(); ++i)
            if (status.hasSession && folders[i] == status.folder)
                selected = i + 2;

        folderBox.setSelectedId (selected, juce::dontSendNotification);
    }

    void timerCallback() override
    {
        if (! isShowing())
            return;

        // À l'ouverture : le focus, pour qu'Espace relise sans cliquer d'abord
        if (! focusTaken)
        {
            focusTaken = true;
            grabKeyboardFocus();
        }

        refresh();
    }

    ShowEngine& engine;
    rc::modules::RecorderModule& module;
    const juce::String nodeId;
    ShowEngine::RecorderStatus status;
    juce::String message, thumbnailSignature, folderSignature;
    juce::Array<juce::File> folders;
    int folderTicks = 0;
    juce::Label folderLabel, nameLabel;
    juce::ComboBox folderBox;
    juce::TextEditor nameEditor;
    bool focusTaken = false;

    juce::TextButton recordButton, playButton, resetButton;
    std::unique_ptr<juce::ButtonParameterAttachment> recordAttachment;
    juce::Label timeLabel, statusLabel;
    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::SliderParameterAttachment> knobAttachments;

    juce::AudioThumbnailCache thumbnailCache;
    juce::OwnedArray<juce::AudioThumbnail> thumbnails;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecorderEditor)
};
