#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Engine/ShowEngine.h"
#include "../Engine/SampleLauncher.h"
#include "NodeColours.h"
#include "Icons.h"
#include "SampleWaveEditor.h"
#include "Strings.h"
#include "Theme.h"

namespace ui
{
    /** Une touche de pad façon MPC : bord en caoutchouc, face rétroéclairée de la couleur
        choisie, qui s'illumine à chaque coup (flash : 0..1). Sert au rack et à l'éditeur. */
    inline void paintSamplePad (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour,
                                const juce::String& text, const juce::String& hint, float flash, float alpha = 1.0f)
    {
        auto corner = area.getWidth() * 0.075f;

        // Logement : caoutchouc sombre, légère ombre intérieure
        g.setColour (ui::theme::palette().base.darker (0.3f).withAlpha (alpha));
        g.fillRoundedRectangle (area, corner + 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f * alpha));
        g.drawRoundedRectangle (area.reduced (1.0f), corner + 2.0f, 2.0f);

        // Face du pad : éclairage faible au repos, vif quand il est frappé
        auto face = area.reduced (area.getWidth() * 0.07f);
        auto lit = colour.darker (0.6f).interpolatedWith (colour.brighter (0.15f), 0.35f + 0.65f * flash);

        juce::ColourGradient gradient (lit.brighter (0.25f).withAlpha (alpha), face.getCentreX(), face.getY(),
                                       lit.darker (0.35f).withAlpha (alpha), face.getCentreX(), face.getBottom(), false);
        g.setGradientFill (gradient);
        g.fillRoundedRectangle (face, corner);

        // Texture « caoutchouc » : un fin grain de points
        g.setColour (juce::Colours::black.withAlpha (0.06f * alpha));
        for (auto y = face.getY() + 4.0f; y < face.getBottom() - 3.0f; y += 4.0f)
            for (auto x = face.getX() + 4.0f + std::fmod (y, 8.0f) * 0.5f; x < face.getRight() - 3.0f; x += 4.0f)
                g.fillRect (x, y, 1.0f, 1.0f);

        // Reflet en haut, bord intérieur
        g.setColour (juce::Colours::white.withAlpha ((0.10f + 0.15f * flash) * alpha));
        g.drawRoundedRectangle (face.reduced (1.0f), corner, 1.5f);

        // Halo quand le pad joue
        if (flash > 0.0f)
        {
            g.setColour (colour.brighter (0.7f).withAlpha (0.55f * flash * alpha));
            g.drawRoundedRectangle (face.expanded (2.5f), corner + 2.0f, 3.0f);
        }

        // Texte de la touche, et la ligne d'aide en bas
        auto textArea = face.reduced (6.0f);
        auto hintArea = textArea.removeFromBottom (juce::jmax (14.0f, face.getHeight() * 0.13f));

        g.setColour (juce::Colours::white.withAlpha (0.95f * alpha));
        g.setFont (juce::Font (juce::FontOptions (juce::jlimit (12.0f, 30.0f, face.getHeight() * 0.15f)).withStyle ("Bold")));
        g.drawFittedText (text, textArea.toNearestInt(), juce::Justification::centred, 3, 0.7f);

        g.setColour (juce::Colours::white.withAlpha (0.6f * alpha));
        g.setFont (juce::Font (juce::FontOptions (juce::jlimit (9.5f, 13.0f, face.getHeight() * 0.08f))));
        g.drawText (hint, hintArea, juce::Justification::centred, true);
    }
}

/**
    Éditeur d'un Sample launcher : la touche (cliquer : jouer, plus fort en haut ; y glisser des
    fichiers : les ajouter), son texte et sa couleur, les réglages (paramètres du module) et la
    liste des samples avec leur plage de vélocité et leur gain. Le crayon d'un sample remplace la
    liste par sa forme d'onde (SampleWaveEditor : décalage et enveloppe).

    Les samples, le texte et la couleur sont dans le modèle (annulables, enregistrés avec le
    projet). Les fichiers ajoutés sont copiés dans le dossier des samples, sans doublon.
*/
class SampleLauncherEditor : public juce::AudioProcessorEditor,
                             public juce::FileDragAndDropTarget,
                             private juce::ValueTree::Listener,
                             private juce::AsyncUpdater,
                             private juce::Timer
{
public:
    SampleLauncherEditor (ShowEngine& e, rc::modules::SampleLauncherModule& m)
        : AudioProcessorEditor (m), engine (e), module (m), nodeId (m.getNodeId())
    {
        title.setFont (juce::Font (juce::FontOptions (17.0f).withStyle ("Bold")));

        pad.owner = this;
        addAndMakeVisible (pad);

        // --- Touche : texte et couleur ------------------------------------------------
        labelLabel.setText (ui::text ("Texte de la touche"), juce::dontSendNotification);
        labelEditor.setTextToShowWhenEmpty (ui::text ("(la note)"), juce::Colours::white.withAlpha (0.35f));
        labelEditor.onReturnKey = [this] { commitLabel(); grabKeyboardFocus(); };
        labelEditor.onFocusLost = [this] { commitLabel(); };

        colourButton.setButtonText (ui::text ("Couleur…"));
        colourButton.onClick = [this] { ui::nodeColours::Picker::launch (engine, juce::StringArray (nodeId)); };

        // --- Réglages (paramètres : MIDI learn, snapshots, automation) -----------------
        noteLabel.setText ("Note", juce::dontSendNotification);
        noteSlider.setSliderStyle (juce::Slider::IncDecButtons);
        noteSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 50, 22);
        noteSlider.onValueChange = [this] { updateNoteName(); };

        learnNoteButton.setButtonText (ui::text ("Apprendre"));
        learnNoteButton.setClickingTogglesState (true);
        learnNoteButton.setTooltip (ui::text ("Jouez une note sur l'entrée MIDI du module : elle devient la note de la touche."));

        channelLabel.setText (ui::text ("Canal"), juce::dontSendNotification);
        channelBox.addItem (ui::text ("Tous les canaux"), 1);
        for (int c = 1; c <= 16; ++c)
            channelBox.addItem (ui::text ("Canal ") + juce::String (c), c + 1);

        volumeLabel.setText ("Volume", juce::dontSendNotification);
        volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        volumeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
        volumeSlider.setDoubleClickReturnValue (true, 0.0);

        velocityToggle.setButtonText (ui::text ("Volume selon la vélocité"));
        noteOffToggle.setButtonText (ui::text ("Note-off : arrête le son (sinon le sample joue jusqu'au bout)"));
        monoToggle.setButtonText (ui::text ("Une seule voix : un nouveau coup coupe le précédent"));

        // --- Samples ------------------------------------------------------------------
        samplesLabel.setText ("Samples", juce::dontSendNotification);
        samplesLabel.setFont (juce::Font (juce::FontOptions (14.0f).withStyle ("Bold")));

        addButton.setButtonText (ui::text ("+ Ajouter…"));
        addButton.onClick = [this] { chooseFiles(); };

        samplesHint.setText (ui::text ("Glissez des fichiers (WAV, MP3…) sur la touche. Une note joue tous les samples dont la "
                                       "plage contient sa vélocité (couches, ou une couche par nuance)."),
                             juce::dontSendNotification);
        samplesHint.setFont (juce::Font (juce::FontOptions (12.0f)));
        samplesHint.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));
        samplesHint.setJustificationType (juce::Justification::topLeft);

        waveEditor.onClose = [this] { showWaveEditor ({}); };
        waveEditor.onPlay = [this]
        {
            if (auto index = waveEditor.sampleIndex(); juce::isPositiveAndBelow (index, rows.size()))
                rows[index]->play.triggerClick();
        };
        addChildComponent (waveEditor);

        velocityMap.owner = this;
        listViewport.setViewedComponent (&listContent, false);
        listViewport.setScrollBarsShown (true, false);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &title, &labelLabel, &labelEditor, &colourButton, &noteLabel, &noteSlider, &noteName, &learnNoteButton,
                 &channelLabel, &channelBox, &volumeLabel, &volumeSlider, &velocityToggle, &noteOffToggle, &monoToggle,
                 &samplesLabel, &addButton, &samplesHint, &velocityMap, &listViewport })
            addAndMakeVisible (c);

        // Liaisons aux paramètres (après la création des contrôles)
        noteAttachment     = std::make_unique<juce::SliderParameterAttachment> (*module.note, noteSlider);
        channelAttachment  = std::make_unique<juce::ComboBoxParameterAttachment> (*module.channel, channelBox);
        volumeAttachment   = std::make_unique<juce::SliderParameterAttachment> (*module.volume, volumeSlider);
        velocityAttachment = std::make_unique<juce::ButtonParameterAttachment> (*module.velocitySensitive, velocityToggle);
        noteOffAttachment  = std::make_unique<juce::ButtonParameterAttachment> (*module.noteOffStops, noteOffToggle);
        monoAttachment     = std::make_unique<juce::ButtonParameterAttachment> (*module.monophonic, monoToggle);

        listened = engine.getShow().getRackTree();
        listened.addListener (this);

        lastHits = module.getHitCount();
        refresh();
        updateNoteName();

        setSize (820, 640);
        setResizable (true, false);
        startTimerHz (30);
    }

    ~SampleLauncherEditor() override
    {
        stopTimer();
        listened.removeListener (this);

        noteAttachment = nullptr;
        channelAttachment = nullptr;
        volumeAttachment = nullptr;
        velocityAttachment = nullptr;
        noteOffAttachment = nullptr;
        monoAttachment = nullptr;

        rows.clear();
        listViewport.setViewedComponent (nullptr, false);
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        ui::theme::paintPanel (g, getLocalBounds());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        title.setBounds (r.removeFromTop (26));
        r.removeFromTop (8);

        // En haut : la touche à gauche, les réglages à droite
        auto top = r.removeFromTop (300);
        auto left = top.removeFromLeft (260);
        pad.setBounds (left.removeFromTop (220).withSizeKeepingCentre (220, 220));
        left.removeFromTop (8);
        labelLabel.setBounds (left.removeFromTop (20));
        auto labelRow = left.removeFromTop (26);
        colourButton.setBounds (labelRow.removeFromRight (90));
        labelRow.removeFromRight (6);
        labelEditor.setBounds (labelRow);

        top.removeFromLeft (20);
        auto row = [&top] (juce::Label& label, int height = 28)
        {
            auto line = top.removeFromTop (height);
            top.removeFromTop (6);
            label.setBounds (line.removeFromLeft (70));
            return line;
        };

        auto noteRow = row (noteLabel);
        noteSlider.setBounds (noteRow.removeFromLeft (140));
        noteRow.removeFromLeft (8);
        learnNoteButton.setBounds (noteRow.removeFromRight (100));
        noteName.setBounds (noteRow);

        channelBox.setBounds (row (channelLabel).removeFromLeft (180));
        volumeSlider.setBounds (row (volumeLabel));
        top.removeFromTop (6);
        velocityToggle.setBounds (top.removeFromTop (24));
        noteOffToggle.setBounds (top.removeFromTop (24));
        monoToggle.setBounds (top.removeFromTop (24));

        // En bas : les samples
        r.removeFromTop (10);
        waveEditor.setBounds (r);
        auto header = r.removeFromTop (26);
        samplesLabel.setBounds (header.removeFromLeft (90));
        addButton.setBounds (header.removeFromRight (110));
        samplesHint.setBounds (r.removeFromTop (34));

        auto mapHeight = juce::jlimit (30, 110, 20 + 12 * rows.size());
        velocityMap.setBounds (r.removeFromTop (mapHeight));
        r.removeFromTop (6);
        listViewport.setBounds (r);

        auto width = r.getWidth() - listViewport.getScrollBarThickness();
        listContent.setSize (width, juce::jmax (1, rows.size() * rowHeight));

        for (int i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (0, i * rowHeight, width, rowHeight - 4);
    }

    // --- Glisser des fichiers n'importe où sur la fenêtre --------------------------------
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (auto& f : files)
            if (engine.isAudioFile (juce::File (f)))
                return true;
        return false;
    }

    void fileDragEnter (const juce::StringArray&, int, int) override   { pad.dropHover = true;  pad.repaint(); }
    void fileDragExit (const juce::StringArray&) override              { pad.dropHover = false; pad.repaint(); }

    void filesDropped (const juce::StringArray& files, int, int) override
    {
        pad.dropHover = false;
        pad.repaint();

        juce::Array<juce::File> list;
        for (auto& f : files)
            list.add (juce::File (f));

        addFiles (list);
    }

private:
    static constexpr int rowHeight = 40;

    rc::RackNode node()   { return engine.getShow().getRackNodeById (nodeId); }

    //==========================================================================
    /** La touche : clic = jouer (vélocité selon la hauteur du clic : fort en haut). */
    struct Pad : public juce::Component
    {
        SampleLauncherEditor* owner = nullptr;
        float flash = 0.0f;
        bool dropHover = false;

        void paint (juce::Graphics& g) override
        {
            auto n = owner->node();
            auto count = n.getNumSamples();
            auto hint = count == 0 ? ui::text ("Déposez un sample")
                                   : juce::String (count) + (count > 1 ? " samples" : " sample");

            ui::paintSamplePad (g, getLocalBounds().toFloat().reduced (4.0f), ui::nodeColours::of (n),
                                owner->padText(), hint, flash);

            if (dropHover)
            {
                g.setColour (juce::Colours::white);
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 18.0f, 2.5f);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            auto ratio = 1.0f - juce::jlimit (0.0f, 1.0f, e.position.y / (float) juce::jmax (1, getHeight()));
            owner->module.preview (juce::jlimit (1, 127, juce::roundToInt (20.0f + ratio * 107.0f)));
        }
    };

    /** Plages de vélocité de tous les samples, sur une même échelle 0-127. */
    struct VelocityMap : public juce::Component
    {
        SampleLauncherEditor* owner = nullptr;
        int lastVelocity = -1;

        void paint (juce::Graphics& g) override
        {
            auto n = owner->node();
            auto colour = ui::nodeColours::of (n);
            auto r = getLocalBounds().toFloat();
            auto axis = r.removeFromBottom (14.0f);
            auto count = n.getNumSamples();

            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.fillRoundedRectangle (r, 4.0f);

            auto xOf = [&r] (int v) { return r.getX() + r.getWidth() * (float) v / 127.0f; };

            g.setFont (juce::Font (juce::FontOptions (10.5f)));
            for (int v : { 0, 32, 64, 96, 127 })
            {
                g.setColour (juce::Colours::white.withAlpha (0.12f));
                g.fillRect (xOf (v), r.getY(), 1.0f, r.getHeight());
                g.setColour (juce::Colours::white.withAlpha (0.5f));
                g.drawText (juce::String (v), juce::Rectangle<float> (xOf (v) - 20.0f, axis.getY(), 40.0f, axis.getHeight()),
                            juce::Justification::centred);
            }

            if (count == 0)
            {
                g.setColour (juce::Colours::white.withAlpha (0.4f));
                g.drawText (ui::text ("Aucun sample"), r, juce::Justification::centred);
                return;
            }

            auto lane = (r.getHeight() - 4.0f) / (float) count;

            for (int i = 0; i < count; ++i)
            {
                auto slot = n.getSample (i);
                auto low = juce::jmin (slot.velocityLow, slot.velocityHigh), high = juce::jmax (slot.velocityLow, slot.velocityHigh);
                auto bar = juce::Rectangle<float> (xOf (low), r.getY() + 2.0f + lane * (float) i, juce::jmax (2.0f, xOf (high) - xOf (low)), lane - 2.0f);

                g.setColour (colour.withAlpha (slot.file.existsAsFile() ? 0.8f : 0.3f));
                g.fillRoundedRectangle (bar, 2.0f);

                if (lane >= 11.0f)
                {
                    g.setColour (juce::Colours::white.withAlpha (0.9f));
                    g.setFont (juce::Font (juce::FontOptions (juce::jmin (11.0f, lane - 1.0f))));
                    g.drawText (slot.file.getFileNameWithoutExtension(), bar.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
                }
            }

            // Dernière vélocité jouée
            if (lastVelocity > 0)
            {
                g.setColour (juce::Colours::white);
                g.fillRect (xOf (lastVelocity) - 1.0f, r.getY(), 2.0f, r.getHeight());
            }
        }
    };

    /** Une ligne de la liste : fichier, plage de vélocité, gain, écoute, retrait. */
    struct SampleRow : public juce::Component
    {
        SampleRow (SampleLauncherEditor& o, int i) : owner (o), index (i)
        {
            name.setMinimumHorizontalScale (0.7f);
            addAndMakeVisible (name);

            for (auto* s : { &low, &high })
            {
                s->setSliderStyle (juce::Slider::IncDecButtons);
                s->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 22);
                s->setRange (0, 127, 1);
                s->onValueChange = [this] { changeRange(); };
                addAndMakeVisible (s);
            }

            rangeLabel.setText (ui::text ("Vélocité"), juce::dontSendNotification);
            rangeLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
            toLabel.setText (ui::text ("à"), juce::dontSendNotification);
            toLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
            addAndMakeVisible (rangeLabel);
            addAndMakeVisible (toLabel);

            gain.setSliderStyle (juce::Slider::LinearBar);
            gain.setRange (-24.0, 12.0, 0.1);
            gain.setTextValueSuffix (" dB");
            gain.setDoubleClickReturnValue (true, 0.0);
            gain.setTooltip (ui::text ("Gain du sample"));
            gain.onDragStart = [this] { dragging = true; owner.engine.getShow().getUndoManager().beginNewTransaction(); };
            gain.onDragEnd = [this] { dragging = false; };
            gain.onValueChange = [this]
            {
                if (updating) return;
                if (! dragging) owner.engine.getShow().getUndoManager().beginNewTransaction();
                owner.node().setSampleGain (index, gain.getValue());
            };
            addAndMakeVisible (gain);

            play.setButtonText (ui::text ("▶"));
            play.setTooltip (ui::text ("Écouter (vélocité au milieu de la plage)"));
            play.onClick = [this] { owner.module.preview (juce::jmax (1, ((int) low.getValue() + (int) high.getValue()) / 2)); };
            addAndMakeVisible (play);

            ui::icons::set (edit, "pencil");
            edit.setTooltip (ui::text ("Décalage et enveloppe"));
            edit.onClick = [this] { owner.showWaveEditor (owner.node().getSample (index).state[rc::ids::id].toString()); };
            addAndMakeVisible (edit);

            remove.setButtonText (ui::text ("✕"));
            remove.setTooltip (ui::text ("Retirer ce sample (le fichier reste sur le disque)"));
            remove.onClick = [this]
            {
                owner.engine.getShow().getUndoManager().beginNewTransaction();
                owner.node().removeSample (index);
            };
            addAndMakeVisible (remove);

            update();
        }

        void update()
        {
            auto slot = owner.node().getSample (index);
            updating = true;

            name.setText (slot.file.getFileName(), juce::dontSendNotification);
            name.setTooltip (slot.file.getFullPathName());
            name.setColour (juce::Label::textColourId, slot.file.existsAsFile() ? juce::Colours::white
                                                                               : ui::theme::palette().stop);
            if (! slot.file.existsAsFile())
                name.setText (slot.file.getFileName() + ui::text ("  (introuvable)"), juce::dontSendNotification);

            low.setValue (slot.velocityLow, juce::dontSendNotification);
            high.setValue (slot.velocityHigh, juce::dontSendNotification);

            if (! dragging)
                gain.setValue (slot.gainDb, juce::dontSendNotification);

            updating = false;
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (2, 4);
            remove.setBounds (r.removeFromRight (30));
            r.removeFromRight (4);
            play.setBounds (r.removeFromRight (30));
            r.removeFromRight (4);
            edit.setBounds (r.removeFromRight (30));
            r.removeFromRight (8);
            gain.setBounds (r.removeFromRight (120));
            r.removeFromRight (10);
            high.setBounds (r.removeFromRight (100));
            toLabel.setBounds (r.removeFromRight (20));
            low.setBounds (r.removeFromRight (100));
            rangeLabel.setBounds (r.removeFromRight (62));
            r.removeFromRight (6);
            name.setBounds (r);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colours::white.withAlpha (index % 2 == 0 ? 0.05f : 0.025f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }

        void changeRange()
        {
            if (updating)
                return;

            owner.engine.getShow().getUndoManager().beginNewTransaction();
            owner.node().setSampleRange (index, (int) low.getValue(), (int) high.getValue());
        }

        SampleLauncherEditor& owner;
        const int index;
        juce::Label name, rangeLabel, toLabel;
        juce::Slider low, high, gain;
        juce::TextButton edit, play, remove;
        bool updating = false, dragging = false;
    };

    //==========================================================================
    /** Montre l'édition d'un sample à la place de la liste ; identifiant vide : retour à la liste. */
    void showWaveEditor (const juce::String& sampleId)
    {
        waveEditor.setSampleId (sampleId);
        auto editing = sampleId.isNotEmpty() && waveEditor.refresh (ui::nodeColours::of (node()));

        waveEditor.setVisible (editing);

        for (auto* c : std::initializer_list<juce::Component*> { &samplesLabel, &addButton, &samplesHint, &velocityMap, &listViewport })
            c->setVisible (! editing);
    }

    juce::String padText()
    {
        if (auto label = node().getPadLabel(); label.isNotEmpty())
            return label;

        return rc::midi::noteName (module.getNote()) + ui::text (" · ") + juce::String (module.getNote());
    }

    void updateNoteName()
    {
        noteName.setText (rc::midi::noteName ((int) noteSlider.getValue()), juce::dontSendNotification);
        pad.repaint();
    }

    void commitLabel()
    {
        auto n = node();
        auto text = labelEditor.getText().trim();

        if (n.isValid() && text != n.getPadLabel())
        {
            engine.getShow().getUndoManager().beginNewTransaction();
            n.setPadLabel (text);
        }
    }

    void chooseFiles()
    {
        chooser = std::make_unique<juce::FileChooser> (ui::text ("Ajouter des samples"), engine.getSamplesFolder(),
                                                       engine.getFormatManager().getWildcardForAllFormats());

        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectMultipleItems,
                              [safe = juce::Component::SafePointer<SampleLauncherEditor> (this)] (const juce::FileChooser& fc)
        {
            if (safe != nullptr)
                safe->addFiles (fc.getResults());
        });
    }

    /** Copie les fichiers dans le dossier des samples (sans doublon) et les ajoute à la touche. */
    void addFiles (const juce::Array<juce::File>& files)
    {
        juce::Array<juce::File> imported;
        juce::StringArray failed;

        for (auto& file : files)
        {
            if (! engine.isAudioFile (file))
                continue;

            if (auto copy = engine.importSample (file); copy != juce::File())
                imported.add (copy);
            else
                failed.add (file.getFileName());
        }

        if (! failed.isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Samples",
                                                    ui::text ("Copie impossible dans ") + engine.getSamplesFolder().getFullPathName()
                                                      + " :\n" + failed.joinIntoString ("\n"));

        auto n = node();
        if (imported.isEmpty() || ! n.isValid())
            return;

        engine.getShow().getUndoManager().beginNewTransaction();
        for (auto& file : imported)
            n.addSample (file, 1, 127);
    }

    /** Relit le modèle : lignes recréées si la liste a changé, sinon simplement mises à jour. */
    void refresh()
    {
        auto n = node();
        title.setText (n.getName(), juce::dontSendNotification);

        if (! labelEditor.hasKeyboardFocus (true))
            labelEditor.setText (n.getPadLabel(), false);

        juce::String signature;
        for (int i = 0; i < n.getNumSamples(); ++i)
            signature << n.getSample (i).state[rc::ids::id].toString() << ";";

        if (signature != rowsSignature)
        {
            rowsSignature = signature;
            rows.clear();

            for (int i = 0; i < n.getNumSamples(); ++i)
                listContent.addAndMakeVisible (rows.add (new SampleRow (*this, i)));

            resized();
        }
        else
        {
            for (auto* r : rows)
                r->update();
        }

        if (waveEditor.isVisible() && ! waveEditor.refresh (ui::nodeColours::of (n)))
            showWaveEditor ({});   // sample retiré (annulation)

        pad.repaint();
        velocityMap.repaint();
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override   { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override                { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override
    {
        if (node().isValid())
            refresh();
    }

    void timerCallback() override
    {
        // La touche s'allume à chaque coup (MIDI ou clic)
        auto hits = module.getHitCount();

        if (hits != lastHits)
        {
            lastHits = hits;
            auto velocity = module.getLastVelocity();
            pad.flash = 0.35f + 0.65f * (float) velocity / 127.0f;
            velocityMap.lastVelocity = velocity;
            velocityMap.repaint();
        }
        else if (pad.flash > 0.0f)
        {
            pad.flash = pad.flash > 0.02f ? pad.flash * 0.82f : 0.0f;
        }

        // « Apprendre » : la prochaine note reçue devient celle de la touche
        module.setLearning (learnNoteButton.getToggleState());

        if (auto learned = module.takeLearnedNote(); learned >= 0 && learnNoteButton.getToggleState())
        {
            module.note->setValueNotifyingHost (module.note->convertTo0to1 ((float) learned));
            learnNoteButton.setToggleState (false, juce::dontSendNotification);
            module.setLearning (false);
        }

        pad.repaint();
    }

    ShowEngine& engine;
    rc::modules::SampleLauncherModule& module;
    const juce::String nodeId;
    juce::ValueTree listened;
    int lastHits = 0;
    juce::String rowsSignature;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Label title, labelLabel, noteLabel, noteName, channelLabel, volumeLabel, samplesLabel, samplesHint;
    juce::TextEditor labelEditor;
    juce::TextButton colourButton, learnNoteButton, addButton;
    juce::Slider noteSlider, volumeSlider;
    juce::ComboBox channelBox;
    juce::ToggleButton velocityToggle, noteOffToggle, monoToggle;

    Pad pad;
    VelocityMap velocityMap;
    juce::Viewport listViewport;
    juce::Component listContent;
    juce::OwnedArray<SampleRow> rows;
    ui::SampleWaveEditor waveEditor { engine, nodeId };

    // Liaisons aux paramètres : détruites avant les contrôles (voir le destructeur)
    std::unique_ptr<juce::SliderParameterAttachment> noteAttachment, volumeAttachment;
    std::unique_ptr<juce::ComboBoxParameterAttachment> channelAttachment;
    std::unique_ptr<juce::ButtonParameterAttachment> velocityAttachment, noteOffAttachment, monoAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleLauncherEditor)
};
