#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/ShowEngine.h"
#include "Dialogs.h"
#include "Strings.h"
#include "Theme.h"
#include "Icons.h"

/**
    Onglet LFO : créer des oscillateurs et les affecter à des paramètres du rack.

      - Forme : sinus, carré, triangle.
      - Fréquence : en temps (calée sur la position dans la chanson : le même passage donne
        toujours le même mouvement ; à l'arrêt, le LFO tourne librement au tempo), ou en Hz.
      - Amplitude et offset (0 à 100 %) : sortie = offset + amplitude × onde, bornée à 0..100 %.
        Un offset évite par exemple de « passer par zéro ».
      - Phase : décalage du départ (0 à 360°).
      - Cibles : n'importe quel paramètre du rack, chacun avec sa plage (min / max).
*/
class LfoView : public juce::Component,
                public juce::ListBoxModel,
                private juce::ValueTree::Listener,
                private juce::ChangeListener,
                private juce::AsyncUpdater,
                private juce::Timer
{
public:
    explicit LfoView (ShowEngine& e) : engine (e)
    {
        title.setText ("LFO", juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (18.0f).withStyle ("Bold")));

        list.setModel (this);
        list.setRowHeight (28);

        addButton.setButtonText ("LFO");
        ui::icons::set (addButton, "plus");
        addButton.onClick = [this]
        {
            auto& show = engine.getShow();
            show.getUndoManager().beginNewTransaction();
            auto lfo = show.addLfo ("LFO " + juce::String (show.getNumLfos() + 1));
            selectedId = lfo.getId();
            refresh();
        };

        removeButton.setButtonText (ui::text ("Supprimer"));
        ui::icons::set (removeButton, "trash");
        removeButton.onClick = [this]
        {
            if (auto lfo = selected(); lfo.isValid())
            {
                engine.getShow().getUndoManager().beginNewTransaction();
                engine.getShow().removeLfo (lfo);
                selectedId = {};
            }
        };

        renameButton.setButtonText (ui::text ("Renommer…"));
        ui::icons::set (renameButton, "pencil");
        renameButton.onClick = [this]
        {
            if (auto lfo = selected(); lfo.isValid())
            {
                auto id = lfo.getId();
                ui::askForText (nameDialog, ui::text ("Renommer le LFO"), lfo.getName(), [this, id] (const juce::String& name)
                {
                    if (auto l = engine.getShow().getLfoById (id); l.isValid())
                    {
                        engine.getShow().getUndoManager().beginNewTransaction();
                        l.setName (name);
                    }
                });
            }
        };

        // --- Réglages -------------------------------------------------------------------
        shapeBox.addItem (ui::text ("Sinus"), 1);
        shapeBox.addItem (ui::text ("Carré"), 2);
        shapeBox.addItem ("Triangle", 3);
        shapeBox.onChange = [this] { edit ([this] (rc::Lfo& l) { l.setShape ((rc::Lfo::Shape) (shapeBox.getSelectedId() - 1)); }); };

        modeBox.addItem (ui::text ("En temps (calé sur la chanson)"), 1);
        modeBox.addItem (ui::text ("En Hz (libre)"), 2);
        modeBox.onChange = [this] { edit ([this] (rc::Lfo& l) { l.setSynced (modeBox.getSelectedId() == 1); }); };

        for (int i = 0; i < juce::numElementsInArray (cycles); ++i)
            cycleBox.addItem (ui::text (cycles[i].label), i + 1);
        cycleBox.onChange = [this]
        {
            auto index = cycleBox.getSelectedId() - 1;
            if (juce::isPositiveAndBelow (index, juce::numElementsInArray (cycles)))
                edit ([index] (rc::Lfo& l) { l.setCycleBeats (cycles[index].beats); });
        };

        setupSlider (hzSlider, 0.01, 40.0, 0.01, " Hz");
        hzSlider.setSkewFactorFromMidPoint (2.0);
        hzSlider.onValueChange = [this] { edit ([this] (rc::Lfo& l) { l.setHz (hzSlider.getValue()); }, hzSlider); };

        setupSlider (amplitudeSlider, 0.0, 100.0, 0.1, " %");
        amplitudeSlider.onValueChange = [this] { edit ([this] (rc::Lfo& l) { l.setAmplitude ((float) amplitudeSlider.getValue() / 100.0f); }, amplitudeSlider); };

        setupSlider (offsetSlider, 0.0, 100.0, 0.1, " %");
        offsetSlider.onValueChange = [this] { edit ([this] (rc::Lfo& l) { l.setOffset ((float) offsetSlider.getValue() / 100.0f); }, offsetSlider); };

        setupSlider (phaseSlider, 0.0, 360.0, 1.0, ui::text ("°"));
        phaseSlider.onValueChange = [this] { edit ([this] (rc::Lfo& l) { l.setPhase ((float) phaseSlider.getValue() / 360.0f); }, phaseSlider); };

        shapeLabel.setText (ui::text ("Forme"), juce::dontSendNotification);
        modeLabel.setText (ui::text ("Fréquence"), juce::dontSendNotification);
        frequencyLabel.setText ("Cycle", juce::dontSendNotification);
        amplitudeLabel.setText ("Amplitude", juce::dontSendNotification);
        offsetLabel.setText ("Offset", juce::dontSendNotification);
        phaseLabel.setText ("Phase", juce::dontSendNotification);
        targetsLabel.setText (ui::text ("Cibles"), juce::dontSendNotification);

        targetsLabel.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));

        assignButton.setButtonText (ui::text ("Affecter à un paramètre…"));
        ui::icons::set (assignButton, "plus");
        assignButton.onClick = [this] { showAssignMenu(); };

        emptyLabel.setText (ui::text ("Créez un LFO avec « + LFO », puis affectez-le à des paramètres du rack."),
                            juce::dontSendNotification);
        emptyLabel.setJustificationType (juce::Justification::centred);
        emptyLabel.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));

        targetsViewport.setViewedComponent (&targetsContent, false);
        targetsViewport.setScrollBarsShown (true, false);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &title, &list, &addButton, &removeButton, &renameButton,
                 &shapeLabel, &shapeBox, &modeLabel, &modeBox, &frequencyLabel, &cycleBox, &hzSlider,
                 &amplitudeLabel, &amplitudeSlider, &offsetLabel, &offsetSlider, &phaseLabel, &phaseSlider,
                 &targetsLabel, &assignButton, &targetsViewport, &emptyLabel, &preview })
        {
            addAndMakeVisible (c);
            c->setWantsKeyboardFocus (false);
        }

        preview.owner = this;

        engine.addChangeListener (this);
        attach();
        startTimerHz (30);
    }

    ~LfoView() override
    {
        engine.removeChangeListener (this);
        listenedState.removeListener (this);
        list.setModel (nullptr);
        targetsViewport.setViewedComponent (nullptr, false);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.1f));
        g.setColour (findColour (juce::ListBox::outlineColourId).withAlpha (0.4f));
        g.fillRect (listWidth + 16, 50, 1, getHeight() - 60);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (30));
        r.removeFromTop (8);

        auto left = r.removeFromLeft (listWidth);
        auto buttons = left.removeFromBottom (28);
        addButton.setBounds (buttons.removeFromLeft (70));
        buttons.removeFromLeft (4);
        renameButton.setBounds (buttons.removeFromLeft (80));
        buttons.removeFromLeft (4);
        removeButton.setBounds (buttons);
        left.removeFromBottom (6);
        list.setBounds (left);

        r.removeFromLeft (24);
        emptyLabel.setBounds (r);

        auto settings = r.removeFromLeft (juce::jmin (420, r.getWidth() / 2));
        auto row = [&settings] (juce::Label& label, juce::Component& control)
        {
            auto line = settings.removeFromTop (28);
            settings.removeFromTop (6);
            label.setBounds (line.removeFromLeft (100));
            control.setBounds (line);
        };

        row (shapeLabel, shapeBox);
        row (modeLabel, modeBox);
        auto frequencyLine = settings.removeFromTop (28);
        settings.removeFromTop (6);
        frequencyLabel.setBounds (frequencyLine.removeFromLeft (100));
        cycleBox.setBounds (frequencyLine);
        hzSlider.setBounds (frequencyLine);
        row (amplitudeLabel, amplitudeSlider);
        row (offsetLabel, offsetSlider);
        row (phaseLabel, phaseSlider);
        settings.removeFromTop (8);
        preview.setBounds (settings.removeFromTop (juce::jmin (160, settings.getHeight())));

        r.removeFromLeft (24);
        auto targetsHeader = r.removeFromTop (28);
        assignButton.setBounds (targetsHeader.removeFromRight (220));
        targetsLabel.setBounds (targetsHeader);
        r.removeFromTop (6);
        targetsViewport.setBounds (r);
        layoutTargets();
    }

    // --- ListBoxModel -------------------------------------------------------------
    int getNumRows() override   { return engine.getShow().getNumLfos(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool isSelected) override
    {
        auto lfo = engine.getShow().getLfo (row);
        if (! lfo.isValid())
            return;

        if (isSelected)
            g.fillAll (findColour (juce::TextEditor::highlightColourId));

        g.setColour (findColour (juce::ListBox::textColourId));
        g.setFont (juce::Font (juce::FontOptions (15.0f)));
        g.drawText (lfo.getName(), 10, 0, w - 60, h, juce::Justification::centredLeft, true);

        g.setColour (ui::theme::palette().warn.withAlpha (0.8f));
        g.fillRect (w - 46.0f, h * 0.5f - 3.0f, 36.0f * engine.getLfoValue (row), 6.0f);
    }

    void selectedRowsChanged (int row) override
    {
        auto lfo = engine.getShow().getLfo (row);
        selectedId = lfo.isValid() ? lfo.getId() : juce::String();
        refreshEditor();
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override   { renameButton.triggerClick(); }

private:
    //==========================================================================
    struct Cycle { const char* label; double beats; };
    static constexpr Cycle cycles[] = {
        { "1/16 (double croche)", 0.25 }, { "1/8 (croche)", 0.5 }, { "1/4 (noire)", 1.0 }, { "1/2 (blanche)", 2.0 },
        { "1 mesure (4 temps)", 4.0 }, { "2 mesures", 8.0 }, { "4 mesures", 16.0 }, { "8 mesures", 32.0 }, { "16 mesures", 64.0 },
        { "1/8 triolet", 1.0 / 3.0 }, { "1/4 triolet", 2.0 / 3.0 }, { "1/4 pointée", 1.5 }
    };

    static constexpr int listWidth = 240;

    //==========================================================================
    /** Aperçu : une période de l'onde, la plage de sortie et la valeur en cours. */
    struct Preview : public juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            g.fillRoundedRectangle (r, 6.0f);

            auto lfo = owner != nullptr ? owner->selected() : rc::Lfo();
            if (! lfo.isValid())
                return;

            auto inner = r.reduced (10.0f, 10.0f);
            auto toY = [&inner] (float v) { return inner.getBottom() - inner.getHeight() * v; };

            // Plage de sortie
            auto low = juce::jlimit (0.0f, 1.0f, lfo.getOffset());
            auto high = juce::jlimit (0.0f, 1.0f, lfo.getOffset() + lfo.getAmplitude());
            g.setColour (ui::theme::palette().warn.withAlpha (0.12f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (inner.getX(), toY (high), inner.getRight(), toY (low)));

            juce::Path wave;
            for (int i = 0; i <= 200; ++i)
            {
                auto p = i / 200.0;
                auto w = rc::Lfo::waveAt (lfo.getShape(), p + lfo.getPhase());
                auto v = juce::jlimit (0.0f, 1.0f, lfo.getOffset() + lfo.getAmplitude() * (w + 1.0f) * 0.5f);
                auto point = juce::Point<float> (inner.getX() + inner.getWidth() * (float) p, toY (v));

                if (i == 0) wave.startNewSubPath (point);
                else        wave.lineTo (point);
            }

            g.setColour (ui::theme::palette().warn);
            g.strokePath (wave, juce::PathStrokeType (2.0f));

            // Valeur en cours
            auto index = owner->engine.getShow().getLfosTree().indexOf (lfo.state);
            auto value = owner->engine.getLfoValue (index);
            g.setColour (juce::Colours::white);
            g.fillRect (inner.getRight() + 2.0f, toY (value) - 2.0f, 6.0f, 4.0f);

            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText (juce::String (juce::roundToInt (value * 100.0f)) + " %", r.reduced (8.0f, 4.0f), juce::Justification::topRight);
        }

        LfoView* owner = nullptr;
    };

    //==========================================================================
    /** Une cible : paramètre, plage, suppression. */
    struct TargetRow : public juce::Component
    {
        TargetRow (LfoView& o, int targetIndex, const juce::String& name, float min, float max)
            : owner (o), index (targetIndex)
        {
            label.setText (name, juce::dontSendNotification);
            label.setTooltip (name);
            label.setMinimumHorizontalScale (0.7f);

            range.setSliderStyle (juce::Slider::TwoValueHorizontal);
            range.setRange (0.0, 100.0, 0.1);
            range.setMinAndMaxValues (min * 100.0, max * 100.0, juce::dontSendNotification);
            range.setTooltip (ui::text ("Plage du paramètre parcourue par le LFO"));
            range.onDragStart = [this] { owner.engine.getShow().getUndoManager().beginNewTransaction(); };
            range.onValueChange = [this]
            {
                if (auto lfo = owner.selected(); lfo.isValid())
                    lfo.setTargetRange (index, (float) range.getMinValue() / 100.0f, (float) range.getMaxValue() / 100.0f);
                rangeText.setText (juce::String (range.getMinValue(), 0) + ui::text (" – ") + juce::String (range.getMaxValue(), 0) + " %",
                                   juce::dontSendNotification);
            };

            rangeText.setText (juce::String (min * 100.0f, 0) + ui::text (" – ") + juce::String (max * 100.0f, 0) + " %",
                               juce::dontSendNotification);
            rangeText.setJustificationType (juce::Justification::centredRight);

            ui::icons::set (removeButton, "x");
            removeButton.setTooltip (ui::text ("Retirer cette cible"));
            removeButton.onClick = [this]
            {
                if (auto lfo = owner.selected(); lfo.isValid())
                {
                    owner.engine.getShow().getUndoManager().beginNewTransaction();
                    lfo.removeTarget (index);
                }
            };

            for (auto* c : std::initializer_list<juce::Component*> { &label, &range, &rangeText, &removeButton })
            {
                addAndMakeVisible (c);
                c->setWantsKeyboardFocus (false);
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (findColour (juce::ResizableWindow::backgroundColourId).darker (0.2f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (8, 4);
            removeButton.setBounds (r.removeFromRight (28).withSizeKeepingCentre (28, 24));
            auto top = r.removeFromTop (r.getHeight() / 2);
            rangeText.setBounds (top.removeFromRight (90));
            label.setBounds (top);
            range.setBounds (r);
        }

        LfoView& owner;
        const int index;
        juce::Label label, rangeText;
        juce::Slider range;
        juce::TextButton removeButton;
    };

    //==========================================================================
    rc::Lfo selected()   { return engine.getShow().getLfoById (selectedId); }

    template <typename Change>
    void edit (Change&& change, juce::Slider& slider)
    {
        if (refreshing)
            return;

        if (! slider.isMouseButtonDown() || ! inGesture)
            engine.getShow().getUndoManager().beginNewTransaction();

        inGesture = slider.isMouseButtonDown();

        if (auto lfo = selected(); lfo.isValid())
            change (lfo);
    }

    template <typename Change>
    void edit (Change&& change)
    {
        if (refreshing)
            return;

        engine.getShow().getUndoManager().beginNewTransaction();

        if (auto lfo = selected(); lfo.isValid())
            change (lfo);
    }

    void setupSlider (juce::Slider& s, double min, double max, double step, const juce::String& suffix)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setRange (min, max, step);
        s.setTextValueSuffix (suffix);
        s.onDragEnd = [this] { inGesture = false; };
    }

    juce::String nodeTitle (const rc::RackNode& node)
    {
        if (node.getType() == rc::rack::track)
        {
            auto track = engine.getShow().getTrackById (node.getTrackId());
            auto song = engine.getShow().getSongOfTrack (node.getTrackId());
            return ui::text (track.isMidi() ? "Piste MIDI · " : "Piste · ") + track.getName()
                     + (song.isValid() ? " (" + song.getName() + ")" : juce::String());
        }

        return node.getName();
    }

    juce::String targetTitle (const rc::Lfo::Target& target)
    {
        auto node = engine.getShow().getRackNodeById (target.nodeId);
        auto* parameter = engine.findParameter (target.nodeId, target.paramId);

        return (node.isValid() ? nodeTitle (node) : juce::String ("?")) + ui::text (" · ")
                 + (parameter != nullptr ? engine.getParameterDisplayName (target.nodeId, *parameter)
                                         : target.paramId + ui::text (" (introuvable)"));
    }

    void showAssignMenu()
    {
        auto lfo = selected();
        if (! lfo.isValid())
            return;

        auto& show = engine.getShow();
        auto lfoId = lfo.getId();
        juce::PopupMenu menu;

        auto assign = [this, lfoId] (const juce::String& nodeId, const juce::String& paramId)
        {
            if (auto l = engine.getShow().getLfoById (lfoId); l.isValid())
            {
                engine.getShow().getUndoManager().beginNewTransaction();
                l.addTarget (nodeId, paramId);
            }
        };

        for (int n = 0; n < show.getNumRackNodes(); ++n)
        {
            auto node = show.getRackNode (n);
            auto nodeId = node.getId();
            auto params = engine.getParameters (nodeId);

            if (params.isEmpty())
                continue;

            juce::PopupMenu sub;

            if (auto* touched = engine.getLastTouchedParameter (nodeId))
            {
                auto paramId = ShowEngine::getParameterId (*touched);
                sub.addItem (ui::text ("Dernier touché : ") + engine.getParameterDisplayName (nodeId, *touched),
                             [assign, nodeId, paramId] { assign (nodeId, paramId); });
                sub.addSeparator();
            }

            for (auto* p : params)
            {
                auto paramId = ShowEngine::getParameterId (*p);
                sub.addItem (engine.getParameterDisplayName (nodeId, *p), [assign, nodeId, paramId] { assign (nodeId, paramId); });
            }

            menu.addSubMenu (nodeTitle (node), sub);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&assignButton));
    }

    //==========================================================================
    void attach()
    {
        listenedState.removeListener (this);
        listenedState = engine.getShow().getState();
        listenedState.addListener (this);
        selectedId = {};
        refresh();
    }

    void refresh()
    {
        list.updateContent();

        // Sélection : le LFO choisi, sinon le premier
        auto& show = engine.getShow();
        auto index = show.getLfosTree().indexOf (selected().state);

        if (index < 0 && show.getNumLfos() > 0)
        {
            index = 0;
            selectedId = show.getLfo (0).getId();
        }

        list.selectRow (index, true, true);
        list.repaint();
        refreshEditor();
    }

    void refreshEditor()
    {
        auto lfo = selected();
        auto has = lfo.isValid();

        for (auto* c : std::initializer_list<juce::Component*> {
                 &shapeLabel, &shapeBox, &modeLabel, &modeBox, &frequencyLabel, &amplitudeLabel, &amplitudeSlider,
                 &offsetLabel, &offsetSlider, &phaseLabel, &phaseSlider, &targetsLabel, &assignButton, &targetsViewport, &preview })
            c->setVisible (has);

        emptyLabel.setVisible (! has);
        removeButton.setEnabled (has);
        renameButton.setEnabled (has);

        if (! has)
        {
            cycleBox.setVisible (false);
            hzSlider.setVisible (false);
            targetsContent.rows.clear();
            return;
        }

        const juce::ScopedValueSetter<bool> guard (refreshing, true);

        shapeBox.setSelectedId ((int) lfo.getShape() + 1, juce::dontSendNotification);
        modeBox.setSelectedId (lfo.isSynced() ? 1 : 2, juce::dontSendNotification);
        cycleBox.setVisible (lfo.isSynced());
        hzSlider.setVisible (! lfo.isSynced());

        int cycleId = 0;
        for (int i = 0; i < juce::numElementsInArray (cycles); ++i)
            if (std::abs (cycles[i].beats - lfo.getCycleBeats()) < 1.0e-6)
                cycleId = i + 1;
        cycleBox.setSelectedId (cycleId, juce::dontSendNotification);

        if (! hzSlider.isMouseButtonDown())         hzSlider.setValue (lfo.getHz(), juce::dontSendNotification);
        if (! amplitudeSlider.isMouseButtonDown())  amplitudeSlider.setValue (lfo.getAmplitude() * 100.0, juce::dontSendNotification);
        if (! offsetSlider.isMouseButtonDown())     offsetSlider.setValue (lfo.getOffset() * 100.0, juce::dontSendNotification);
        if (! phaseSlider.isMouseButtonDown())      phaseSlider.setValue (lfo.getPhase() * 360.0, juce::dontSendNotification);

        // Cibles : reconstruites si elles ont changé (pas pendant qu'on règle une plage)
        juce::String signature;
        for (int t = 0; t < lfo.getNumTargets(); ++t)
            signature << lfo.getTarget (t).nodeId << "|" << lfo.getTarget (t).paramId << ";";

        auto dragging = false;
        for (auto* row : targetsContent.rows)
            dragging = dragging || row->range.isMouseButtonDown();

        if ((signature != targetsSignature || targetsLfoId != lfo.getId()) && ! dragging)
        {
            targetsSignature = signature;
            targetsLfoId = lfo.getId();
            targetsContent.rows.clear();

            for (int t = 0; t < lfo.getNumTargets(); ++t)
            {
                auto target = lfo.getTarget (t);
                targetsContent.addAndMakeVisible (targetsContent.rows.add (new TargetRow (*this, t, targetTitle (target), target.min, target.max)));
            }

            layoutTargets();
        }

        preview.repaint();
    }

    void layoutTargets()
    {
        auto width = juce::jmax (100, targetsViewport.getWidth() - targetsViewport.getScrollBarThickness());
        int y = 0;

        for (auto* row : targetsContent.rows)
        {
            row->setBounds (0, y, width, 56);
            y += 60;
        }

        targetsContent.setSize (width, juce::jmax (y, 10));
    }

    struct TargetsContent : public juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            if (rows.isEmpty())
            {
                g.setColour (findColour (juce::Label::textColourId).withAlpha (0.5f));
                g.drawText (ui::text ("Aucune cible : « + Affecter à un paramètre… »"), getLocalBounds().withHeight (30),
                            juce::Justification::centredLeft);
            }
        }

        juce::OwnedArray<TargetRow> rows;
    };

    //==========================================================================
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (listenedState != engine.getShow().getState())
            attach();
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override              { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override       { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override               { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override                                                   { refresh(); }

    void timerCallback() override
    {
        if (! isShowing())
            return;

        preview.repaint();
        list.repaint();
    }

    //==========================================================================
    ShowEngine& engine;
    juce::ValueTree listenedState;
    juce::String selectedId, targetsSignature, targetsLfoId;
    bool refreshing = false, inGesture = false;

    juce::Label title, emptyLabel;
    juce::ListBox list;
    juce::TextButton addButton, removeButton, renameButton, assignButton;
    juce::Label shapeLabel, modeLabel, frequencyLabel, amplitudeLabel, offsetLabel, phaseLabel, targetsLabel;
    juce::ComboBox shapeBox, modeBox, cycleBox;
    juce::Slider hzSlider, amplitudeSlider, offsetSlider, phaseSlider;
    Preview preview;
    juce::Viewport targetsViewport;
    TargetsContent targetsContent;
    std::unique_ptr<juce::AlertWindow> nameDialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LfoView)
};
