#pragma once

#include "Commands.h"

#include "MidiLearnView.h"
#include "Theme.h"
#include "WindowLayering.h"

/**
    Fenêtre « Paramètres et MIDI learn » d'une node du rack.

    Liste tous ses paramètres (bypass et paramètres du plugin, ou ceux d'une
    node interne : volume, mute…), avec une recherche, un curseur par paramètre,
    son assignation MIDI éventuelle, un bouton « Learn… » et une case « Snap. »
    (rappelé par les snapshots ; décochée par défaut). « Tout inclure / exclure »
    agit sur les paramètres affichés. La node entière peut aussi être écartée.

    Pour un plugin, l'en-tête propose aussi le dernier paramètre touché dans son
    interface : on tourne un bouton dans le plugin, puis « Learn… ».
*/
class ParametersPanel : public juce::Component,
                        public juce::ListBoxModel,
                        private juce::Timer
{
public:
    ParametersPanel (ShowEngine& e, juce::String id) : engine (e), nodeId (std::move (id))
    {
        title.setFont (juce::Font (juce::FontOptions (17.0f).withStyle ("Bold")));
        title.setText (engine.getShow().getRackNodeById (nodeId).getName(), juce::dontSendNotification);

        search.setTextToShowWhenEmpty (ui::text ("Rechercher un paramètre…"),
                                       findColour (juce::Label::textColourId).withAlpha (0.5f));
        search.onTextChange = [this] { refreshList(); };

        lastTouchedLabel.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.8f));
        lastTouchedLearn.setButtonText (ui::text ("Learn…"));
        lastTouchedLearn.onClick = [this]
        {
            if (auto* p = engine.getLastTouchedParameter (nodeId))
                MidiLearnView::launch (engine, nodeId, ShowEngine::getParameterId (*p), lastTouchedLearn.getScreenBounds());
        };

        list.setModel (this);
        list.setRowHeight (30);

        nodeInSnapshots.setButtonText (ui::text ("Cette node est incluse dans les snapshots"));
        nodeInSnapshots.onClick = [this]
        {
            auto node = engine.getShow().getRackNodeById (nodeId);
            if (! node.isValid())
                return;

            engine.getShow().getUndoManager().beginNewTransaction();
            node.setSnapshotExcluded (! nodeInSnapshots.getToggleState());
        };

        includeAllButton.setButtonText (ui::text ("Tout inclure"));
        excludeAllButton.setButtonText (ui::text ("Tout exclure"));
        includeAllButton.setTooltip (ui::text ("Coche « Snap. » pour les paramètres affichés (tient compte de la recherche)"));
        excludeAllButton.setTooltip (ui::text ("Décoche « Snap. » pour les paramètres affichés (tient compte de la recherche)"));
        includeAllButton.onClick = [this] { setVisibleInSnapshots (true); };
        excludeAllButton.onClick = [this] { setVisibleInSnapshots (false); };

        for (auto* c : std::initializer_list<juce::Component*> { &title, &nodeInSnapshots, &search, &lastTouchedLabel,
                                                                  &lastTouchedLearn, &includeAllButton, &excludeAllButton, &list })
            addAndMakeVisible (c);

        refreshList();
        startTimerHz (10);
        setSize (720, 620);
    }

    ~ParametersPanel() override
    {
        list.setModel (nullptr);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto top = r.removeFromTop (26);
        nodeInSnapshots.setBounds (top.removeFromRight (320));
        title.setBounds (top);
        r.removeFromTop (6);
        auto searchRow = r.removeFromTop (28);
        excludeAllButton.setBounds (searchRow.removeFromRight (110));
        searchRow.removeFromRight (6);
        includeAllButton.setBounds (searchRow.removeFromRight (110));
        searchRow.removeFromRight (10);
        search.setBounds (searchRow);
        r.removeFromTop (6);

        auto touched = r.removeFromTop (28);
        lastTouchedLearn.setBounds (touched.removeFromRight (90));
        lastTouchedLabel.setBounds (touched);
        r.removeFromTop (6);

        list.setBounds (r);
    }

    // --- ListBoxModel ---------------------------------------------------------
    int getNumRows() override   { return visible.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int, int, bool) override
    {
        if (row % 2 == 1)
            g.fillAll (findColour (juce::ListBox::backgroundColourId).brighter (0.04f));
    }

    juce::Component* refreshComponentForRow (int row, bool, juce::Component* existing) override
    {
        if (! juce::isPositiveAndBelow (row, visible.size()))
        {
            delete existing;
            return nullptr;
        }

        auto* rowComponent = dynamic_cast<Row*> (existing);

        if (rowComponent == nullptr)
        {
            delete existing;
            rowComponent = new Row (*this);
        }

        rowComponent->setParameter (visible[row]);
        return rowComponent;
    }

    const juce::String& getNodeId() const   { return nodeId; }

private:
    //==========================================================================
    class Row : public juce::Component
    {
    public:
        explicit Row (ParametersPanel& o) : owner (o)
        {
            slider.setSliderStyle (juce::Slider::LinearBar);
            slider.setRange (0.0, 1.0, 0.0);
            slider.textFromValueFunction = [this] (double v)
            {
                if (parameter == nullptr)
                    return juce::String();

                auto label = parameter->getLabel();
                return parameter->getText ((float) v, 32) + (label.isNotEmpty() ? " " + label : juce::String());
            };

            slider.onDragStart = [this] { if (parameter != nullptr) parameter->beginChangeGesture(); };
            slider.onDragEnd   = [this] { if (parameter != nullptr) parameter->endChangeGesture(); };
            slider.onValueChange = [this]
            {
                if (parameter != nullptr)
                    parameter->setValueNotifyingHost ((float) slider.getValue());
            };

            mapping.setColour (juce::Label::textColourId, ui::theme::palette().warn);
            mapping.setJustificationType (juce::Justification::centredRight);

            learn.setButtonText (ui::text ("Learn…"));
            learn.onClick = [this]
            {
                if (parameter != nullptr)
                    MidiLearnView::launch (owner.engine, owner.nodeId, ShowEngine::getParameterId (*parameter),
                                           learn.getScreenBounds());
            };

            inSnapshot.setButtonText ("Snap.");
            inSnapshot.setTooltip (ui::text ("Rappelé par les snapshots (décoché par défaut)"));
            inSnapshot.onClick = [this]
            {
                auto node = owner.engine.getShow().getRackNodeById (owner.nodeId);
                if (parameter == nullptr || ! node.isValid())
                    return;

                owner.engine.getShow().getUndoManager().beginNewTransaction();
                node.setParametersInSnapshots (juce::StringArray (ShowEngine::getParameterId (*parameter)), inSnapshot.getToggleState());
            };

            for (auto* c : std::initializer_list<juce::Component*> { &name, &slider, &mapping, &learn, &inSnapshot })
                addAndMakeVisible (c);
        }

        void setParameter (juce::AudioProcessorParameter* p)
        {
            parameter = p;
            name.setText (owner.engine.getParameterDisplayName (owner.nodeId, *p), juce::dontSendNotification);
            refresh();
        }

        void refresh()
        {
            if (parameter == nullptr)
                return;

            if (! slider.isMouseButtonDown())
                slider.setValue (parameter->getValue(), juce::dontSendNotification);

            slider.updateText();

            auto paramId = ShowEngine::getParameterId (*parameter);
            auto m = owner.engine.getShow().findMidiMapping (owner.nodeId, paramId);
            mapping.setText (m.isValid() ? m.describe() : juce::String(), juce::dontSendNotification);

            auto node = owner.engine.getShow().getRackNodeById (owner.nodeId);
            inSnapshot.setToggleState (node.isParameterInSnapshots (paramId), juce::dontSendNotification);
            inSnapshot.setEnabled (! node.isSnapshotExcluded());
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (4, 3);
            inSnapshot.setBounds (r.removeFromRight (64));
            r.removeFromRight (4);
            learn.setBounds (r.removeFromRight (80));
            r.removeFromRight (6);
            mapping.setBounds (r.removeFromRight (190));
            r.removeFromRight (6);
            name.setBounds (r.removeFromLeft (r.getWidth() / 2));
            slider.setBounds (r);
        }

    private:
        ParametersPanel& owner;
        juce::AudioProcessorParameter* parameter = nullptr;
        juce::Label name, mapping;
        juce::Slider slider;
        juce::TextButton learn;
        juce::ToggleButton inSnapshot;
    };

    //==========================================================================
    void refreshList()
    {
        visible.clear();
        auto filter = search.getText().trim();

        for (auto* p : engine.getParameters (nodeId))
            if (filter.isEmpty() || engine.getParameterDisplayName (nodeId, *p).containsIgnoreCase (filter))
                visible.add (p);

        list.updateContent();
        list.repaint();
    }

    void setVisibleInSnapshots (bool included)
    {
        auto node = engine.getShow().getRackNodeById (nodeId);
        if (! node.isValid())
            return;

        juce::StringArray paramIds;
        for (auto* p : visible)
            paramIds.add (ShowEngine::getParameterId (*p));

        engine.getShow().getUndoManager().beginNewTransaction();
        node.setParametersInSnapshots (paramIds, included);
    }

    void timerCallback() override
    {
        // Valeurs et assignations des lignes visibles (le MIDI ou le plugin les font bouger).
        for (int row = 0; row < visible.size(); ++row)
            if (auto* rowComponent = dynamic_cast<Row*> (list.getComponentForRowNumber (row)))
                rowComponent->refresh();

        nodeInSnapshots.setToggleState (! engine.getShow().getRackNodeById (nodeId).isSnapshotExcluded(),
                                         juce::dontSendNotification);

        auto* touched = engine.getLastTouchedParameter (nodeId);
        lastTouchedLearn.setEnabled (touched != nullptr);
        lastTouchedLabel.setText (touched != nullptr
                                    ? ui::text ("Dernier paramètre touché dans le plugin : ")
                                        + engine.getParameterDisplayName (nodeId, *touched)
                                    : ui::text ("Touchez un réglage dans l'interface du plugin pour l'assigner directement."),
                                  juce::dontSendNotification);
    }

    ShowEngine& engine;
    const juce::String nodeId;
    juce::Array<juce::AudioProcessorParameter*> visible;

    juce::Label title, lastTouchedLabel;
    juce::ToggleButton nodeInSnapshots;
    juce::TextEditor search;
    juce::TextButton lastTouchedLearn, includeAllButton, excludeAllButton;
    juce::ListBox list;
};

//==============================================================================
class ParametersWindow : public juce::DocumentWindow
{
public:
    ParametersWindow (ShowEngine& engine, const juce::String& id, std::function<void()> onCloseRequested)
        : DocumentWindow (ui::text ("Paramètres et MIDI learn"), juce::Colours::darkgrey, DocumentWindow::closeButton),
          nodeId (id), onClose (std::move (onCloseRequested))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new ParametersPanel (engine, id), true);
        setResizable (true, false);
        centreWithSize (getWidth(), getHeight());
        ui::commands::attachTo (*this);
        setVisible (true);
    }

    ~ParametersWindow() override
    {
        ui::layering::detachNodeWindow (*this);
        ui::commands::detachFrom (*this);
    }

    void closeButtonPressed() override   { if (onClose != nullptr) onClose(); }

    const juce::String nodeId;

private:
    std::function<void()> onClose;
};
