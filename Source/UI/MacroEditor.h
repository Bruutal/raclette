#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Engine/ShowEngine.h"
#include "../Engine/Modules.h"
#include "../Engine/Macros.h"
#include "Strings.h"

/**
    Éditeur d'un module Macro : déclencheurs (touche, MIDI) et liste d'actions.

    Tout est rangé dans la node du rack (annulable, enregistré avec le projet).
    Le paramètre « Déclencher » du module se règle aussi en MIDI learn, comme les autres.
*/
class MacroEditor : public juce::AudioProcessorEditor,
                    private juce::ValueTree::Listener,
                    private juce::AsyncUpdater
{
public:
    MacroEditor (ShowEngine& e, rc::modules::MacroModule& m)
        : AudioProcessorEditor (m), engine (e), nodeId (m.getNodeId())
    {
        title.setFont (juce::Font (juce::FontOptions (17.0f).withStyle ("Bold")));

        triggersLabel.setText (ui::text ("Déclencheurs"), juce::dontSendNotification);
        actionsLabel.setText (ui::text ("Actions (dans l'ordre)"), juce::dontSendNotification);
        for (auto* l : { &triggersLabel, &actionsLabel })
            l->setFont (juce::Font (juce::FontOptions (14.0f).withStyle ("Bold")));

        // --- Touche -------------------------------------------------------------------
        keyLabel.setText (ui::text ("Touche"), juce::dontSendNotification);
        keyButton.setButtonText (ui::text ("Définir…"));
        keyButton.onClick = [this] { startKeyCapture(); };
        keyClearButton.setButtonText (ui::text ("Effacer"));
        keyClearButton.onClick = [this] { setNodeProperty (rc::ids::keyTrigger, juce::String()); };

        // --- MIDI ---------------------------------------------------------------------
        midiLabel.setText ("MIDI", juce::dontSendNotification);
        midiTypeBox.addItem (ui::text ("Aucun"), 1);
        midiTypeBox.addItem ("Note", 2);
        midiTypeBox.addItem (ui::text ("CC (appui)"), 3);
        midiTypeBox.addItem ("Program Change", 4);
        midiTypeBox.onChange = [this]
        {
            static const char* types[] = { "none", "note", "cc", "pc" };
            auto index = midiTypeBox.getSelectedId() - 1;
            if (juce::isPositiveAndBelow (index, 4))
                setNodeProperty (rc::ids::midiTrigger, juce::String (types[index]));
        };

        midiNumber.setSliderStyle (juce::Slider::IncDecButtons);
        midiNumber.setRange (0, 127, 1);
        midiNumber.onValueChange = [this] { setNodeProperty (rc::ids::triggerNumber, (int) midiNumber.getValue()); };

        midiChannelBox.addItem (ui::text ("Tous canaux"), 1);
        for (int c = 1; c <= 16; ++c)
            midiChannelBox.addItem (ui::text ("Canal ") + juce::String (c), c + 1);
        midiChannelBox.onChange = [this] { setNodeProperty (rc::ids::triggerChannel, midiChannelBox.getSelectedId() - 1); };

        midiHint.setText (ui::text ("Le MIDI arrive par l'entrée MIDI du module : câblez-y une entrée MIDI dans le rack. "
                                    "Le paramètre « Déclencher » s'assigne aussi en MIDI learn."),
                          juce::dontSendNotification);
        midiHint.setFont (juce::Font (juce::FontOptions (12.0f)));
        midiHint.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));
        midiHint.setJustificationType (juce::Justification::topLeft);

        testButton.setButtonText (ui::text ("▶ Déclencher maintenant"));
        testButton.onClick = [this] { engine.runMacro (nodeId); };

        addActionButton.setButtonText ("+ Action");
        addActionButton.onClick = [this] { showAddMenu(); };

        actionsViewport.setViewedComponent (&actionsContent, false);
        actionsViewport.setScrollBarsShown (true, false);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &title, &triggersLabel, &keyLabel, &keyValue, &keyButton, &keyClearButton,
                 &midiLabel, &midiTypeBox, &midiNumber, &midiChannelBox, &midiHint, &testButton,
                 &actionsLabel, &addActionButton, &actionsViewport, &capture })
            addAndMakeVisible (c);

        capture.owner = this;
        capture.setVisible (false);

        listened = engine.getShow().getRackTree();
        listened.addListener (this);

        refresh();
        setSize (680, 600);
        setResizable (true, false);
    }

    ~MacroEditor() override
    {
        listened.removeListener (this);
        actionsViewport.setViewedComponent (nullptr, false);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);
        triggersLabel.setBounds (r.removeFromTop (22));

        auto keyRow = r.removeFromTop (28);
        keyLabel.setBounds (keyRow.removeFromLeft (70));
        keyClearButton.setBounds (keyRow.removeFromRight (80));
        keyRow.removeFromRight (4);
        keyButton.setBounds (keyRow.removeFromRight (90));
        keyRow.removeFromRight (8);
        keyValue.setBounds (keyRow);
        capture.setBounds (keyValue.getBounds());
        r.removeFromTop (6);

        auto midiRow = r.removeFromTop (28);
        midiLabel.setBounds (midiRow.removeFromLeft (70));
        midiTypeBox.setBounds (midiRow.removeFromLeft (150));
        midiRow.removeFromLeft (6);
        midiNumber.setBounds (midiRow.removeFromLeft (110));
        midiRow.removeFromLeft (6);
        midiChannelBox.setBounds (midiRow.removeFromLeft (120));
        r.removeFromTop (2);
        midiHint.setBounds (r.removeFromTop (32).withTrimmedLeft (70));
        r.removeFromTop (4);
        testButton.setBounds (r.removeFromTop (28).removeFromLeft (220));
        r.removeFromTop (12);

        auto actionsHeader = r.removeFromTop (28);
        addActionButton.setBounds (actionsHeader.removeFromRight (110));
        actionsLabel.setBounds (actionsHeader);
        r.removeFromTop (6);
        actionsViewport.setBounds (r);
        layoutRows();
    }

private:
    //==========================================================================
    /** Saisie d'une touche : la prochaine touche pressée devient le déclencheur (Échap : annuler). */
    struct KeyCapture : public juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff1e88e5).withAlpha (0.35f));
            g.setColour (juce::Colours::white);
            g.drawText (ui::text ("Appuyez sur une touche…  (Échap : annuler)"), getLocalBounds(), juce::Justification::centred);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key != juce::KeyPress::escapeKey)
                owner->setNodeProperty (rc::ids::keyTrigger, key.getTextDescription());

            setVisible (false);
            return true;   // la touche ne part pas aux raccourcis
        }

        void focusLost (FocusChangeType) override   { setVisible (false); }

        MacroEditor* owner = nullptr;
    };

    //==========================================================================
    /** Une action de la liste. */
    struct ActionRow : public juce::Component
    {
        ActionRow (MacroEditor& o, int actionIndex) : owner (o), index (actionIndex)
        {
            auto action = owner.action (index);
            auto kind = action[rc::ids::kind].toString();
            auto& show = owner.engine.getShow();

            label.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
            label.setText (owner.kindName (kind), juce::dontSendNotification);
            addAndMakeVisible (label);

            auto addCombo = [this] (juce::ComboBox& box, const juce::Identifier& arg, juce::StringArray texts, juce::StringArray values)
            {
                for (int i = 0; i < texts.size(); ++i)
                    box.addItem (texts[i], i + 1);

                box.setSelectedId (values.indexOf (owner.action (index)[arg].toString()) + 1, juce::dontSendNotification);
                box.onChange = [this, &box, arg, values]
                {
                    auto i = box.getSelectedId() - 1;
                    if (juce::isPositiveAndBelow (i, values.size()))
                        owner.setActionArg (index, arg, values[i]);
                };
                addAndMakeVisible (box);
                controls.add (&box);
            };

            auto addNumber = [this] (juce::Slider& slider, const juce::Identifier& arg, int min, int max, const juce::String& prefix)
            {
                slider.setSliderStyle (juce::Slider::IncDecButtons);
                slider.setRange (min, max, 1);
                slider.setTextValueSuffix ({});
                slider.textFromValueFunction = [prefix] (double v) { return prefix + juce::String ((int) v); };
                slider.setValue ((int) owner.action (index)[arg], juce::dontSendNotification);
                slider.onValueChange = [this, &slider, arg] { owner.setActionArg (index, arg, (int) slider.getValue()); };
                slider.updateText();
                addAndMakeVisible (slider);
                controls.add (&slider);
            };

            if (kind == rc::macros::transport)
            {
                juce::StringArray texts, values;
                for (auto& op : rc::macros::transportOps)
                {
                    texts.add (ui::text (op.label));
                    values.add (op.id);
                }
                addCombo (combo1, rc::ids::argA, texts, values);
            }
            else if (kind == rc::macros::part)
            {
                addNumber (number1, rc::ids::argA, 1, 99, ui::text ("Partie "));
            }
            else if (kind == rc::macros::entry)
            {
                addNumber (number1, rc::ids::argA, 1, 999, ui::text ("Entrée "));
            }
            else if (kind == rc::macros::snapshot)
            {
                juce::StringArray texts, values;
                for (int i = 0; i < show.getNumSnapshots(); ++i)
                {
                    texts.add (show.getSnapshot (i).getName());
                    values.add (show.getSnapshot (i).getId());
                }
                addCombo (combo1, rc::ids::argA, texts, values);
            }
            else if (kind == rc::macros::midi)
            {
                addCombo (combo1, rc::ids::argA, { "Note", "CC", "Program Change" }, { "note", "cc", "pc" });

                juce::StringArray channels, channelValues;
                for (int c = 1; c <= 16; ++c)
                {
                    channels.add (ui::text ("Canal ") + juce::String (c));
                    channelValues.add (juce::String (c));
                }
                addCombo (combo2, rc::ids::argB, channels, channelValues);
                addNumber (number1, rc::ids::argC, 0, 127, ui::text ("N° "));

                if (action[rc::ids::argA].toString() != "pc")
                    addNumber (number2, rc::ids::argD, 0, 127, ui::text ("Val. "));
            }
            else if (kind == rc::macros::bypass)
            {
                juce::StringArray texts, values;
                for (int i = 0; i < show.getNumRackNodes(); ++i)
                    if (auto node = show.getRackNode (i); node.isPlugin())
                    {
                        texts.add (node.getName());
                        values.add (node.getId());
                    }

                addCombo (combo1, rc::ids::argA, texts, values);
                addCombo (combo2, rc::ids::argB, { "Bypass", ui::text ("Actif"), ui::text ("Basculer") }, { "on", "off", "toggle" });
            }
            else if (kind == rc::macros::click)
            {
                addCombo (combo1, rc::ids::argA, { ui::text ("Activer"), ui::text ("Couper"), ui::text ("Basculer") }, { "on", "off", "toggle" });
            }
            else if (kind == rc::macros::param)
            {
                detail.setText (owner.parameterTitle (action[rc::ids::argA].toString(), action[rc::ids::argB].toString()),
                                juce::dontSendNotification);
                addAndMakeVisible (detail);
                controls.add (&detail);

                value.setSliderStyle (juce::Slider::LinearBar);
                value.setRange (0.0, 100.0, 0.1);
                value.setTextValueSuffix (" %");
                value.setValue ((double) action[rc::ids::argC] * 100.0, juce::dontSendNotification);
                value.onDragStart = [this] { owner.engine.getShow().getUndoManager().beginNewTransaction(); };
                value.onValueChange = [this]
                {
                    owner.action (index).setProperty (rc::ids::argC, value.getValue() / 100.0, &owner.engine.getShow().getUndoManager());
                };
                addAndMakeVisible (value);
                controls.add (&value);
            }

            upButton.setButtonText (ui::text ("▲"));
            downButton.setButtonText (ui::text ("▼"));
            removeButton.setButtonText (ui::text ("✕"));
            upButton.onClick = [this] { owner.moveAction (index, index - 1); };
            downButton.onClick = [this] { owner.moveAction (index, index + 1); };
            removeButton.onClick = [this] { owner.removeAction (index); };

            for (auto* b : { &upButton, &downButton, &removeButton })
                addAndMakeVisible (b);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (findColour (juce::ResizableWindow::backgroundColourId).darker (0.2f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 4.0f);
            g.setColour (findColour (juce::Label::textColourId).withAlpha (0.5f));
            g.drawText (juce::String (index + 1), 6, 0, 22, getHeight(), juce::Justification::centred);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 4).withTrimmedLeft (24);
            removeButton.setBounds (r.removeFromRight (28));
            downButton.setBounds (r.removeFromRight (28));
            upButton.setBounds (r.removeFromRight (28));
            r.removeFromRight (8);
            label.setBounds (r.removeFromLeft (150));

            if (controls.isEmpty())
                return;

            auto width = r.getWidth() / controls.size();
            for (auto* c : controls)
                c->setBounds (r.removeFromLeft (width).reduced (2, 0));
        }

        MacroEditor& owner;
        const int index;
        juce::Label label, detail;
        juce::ComboBox combo1, combo2;
        juce::Slider number1, number2, value;
        juce::TextButton upButton, downButton, removeButton;
        juce::Array<juce::Component*> controls;
    };

    struct ActionsContent : public juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            if (rows.isEmpty())
            {
                g.setColour (findColour (juce::Label::textColourId).withAlpha (0.5f));
                g.drawText (ui::text ("Aucune action : « + Action »"), getLocalBounds().withHeight (30), juce::Justification::centredLeft);
            }
        }

        juce::OwnedArray<ActionRow> rows;
    };

    //==========================================================================
    rc::RackNode node()                      { return engine.getShow().getRackNodeById (nodeId); }
    juce::UndoManager& undo()                { return engine.getShow().getUndoManager(); }

    juce::ValueTree action (int index)
    {
        int found = 0;
        for (auto child : node().state)
            if (child.hasType (rc::ids::ACTION) && found++ == index)
                return child;
        return {};
    }

    int numActions()
    {
        int count = 0;
        for (auto child : node().state)
            count += child.hasType (rc::ids::ACTION) ? 1 : 0;
        return count;
    }

    void setNodeProperty (const juce::Identifier& property, const juce::var& v)
    {
        if (refreshing)
            return;

        if (auto n = node(); n.isValid() && n.state[property] != v)
        {
            undo().beginNewTransaction();
            n.state.setProperty (property, v, &undo());
        }
    }

    void setActionArg (int index, const juce::Identifier& arg, const juce::var& v)
    {
        if (auto a = action (index); a.isValid() && a[arg] != v)
        {
            undo().beginNewTransaction();
            a.setProperty (arg, v, &undo());
        }
    }

    void addAction (const juce::String& kind, juce::var a = {}, juce::var b = {}, juce::var c = {}, juce::var d = {})
    {
        auto n = node();
        if (! n.isValid())
            return;

        juce::ValueTree t (rc::ids::ACTION);
        t.setProperty (rc::ids::kind, kind, nullptr);
        t.setProperty (rc::ids::argA, a, nullptr);
        t.setProperty (rc::ids::argB, b, nullptr);
        t.setProperty (rc::ids::argC, c, nullptr);
        t.setProperty (rc::ids::argD, d, nullptr);

        undo().beginNewTransaction();
        n.state.appendChild (t, &undo());
    }

    void moveAction (int from, int to)
    {
        auto n = node();
        auto a = action (from), b = action (to);
        if (! a.isValid() || ! b.isValid())
            return;

        undo().beginNewTransaction();
        n.state.moveChild (n.state.indexOf (a), n.state.indexOf (b), &undo());
    }

    void removeAction (int index)
    {
        if (auto a = action (index); a.isValid())
        {
            undo().beginNewTransaction();
            node().state.removeChild (a, &undo());
        }
    }

    juce::String kindName (const juce::String& kind)
    {
        if (kind == rc::macros::transport) return "Transport";
        if (kind == rc::macros::part)      return ui::text ("Aller à la partie");
        if (kind == rc::macros::entry)     return ui::text ("Aller à l'entrée");
        if (kind == rc::macros::snapshot)  return ui::text ("Rappeler un snapshot");
        if (kind == rc::macros::midi)      return "Envoyer MIDI";
        if (kind == rc::macros::bypass)    return ui::text ("Bypass d'un plugin");
        if (kind == rc::macros::click)     return ui::text ("Clic");
        if (kind == rc::macros::panic)     return ui::text ("Panique");
        if (kind == rc::macros::param)     return ui::text ("Régler un paramètre");
        return kind;
    }

    juce::String parameterTitle (const juce::String& targetNode, const juce::String& paramId)
    {
        auto n = engine.getShow().getRackNodeById (targetNode);
        auto* p = engine.findParameter (targetNode, paramId);
        return (n.isValid() ? n.getName() : juce::String ("?")) + ui::text (" · ")
                 + (p != nullptr ? engine.getParameterDisplayName (targetNode, *p) : paramId);
    }

    void showAddMenu()
    {
        auto& show = engine.getShow();
        juce::PopupMenu menu, transport, snapshots, midiMenu, bypassMenu, clickMenu, params;

        for (auto& op : rc::macros::transportOps)
        {
            juce::String id (op.id);
            transport.addItem (ui::text (op.label), [this, id] { addAction (rc::macros::transport, id); });
        }

        for (int i = 0; i < show.getNumSnapshots(); ++i)
        {
            auto id = show.getSnapshot (i).getId();
            snapshots.addItem (show.getSnapshot (i).getName(), [this, id] { addAction (rc::macros::snapshot, id); });
        }
        if (show.getNumSnapshots() == 0)
            snapshots.addItem (ui::text ("Aucun snapshot"), false, false, [] {});

        midiMenu.addItem ("Note", [this] { addAction (rc::macros::midi, "note", 1, 60, 100); });
        midiMenu.addItem ("CC", [this] { addAction (rc::macros::midi, "cc", 1, 64, 127); });
        midiMenu.addItem ("Program Change", [this] { addAction (rc::macros::midi, "pc", 1, 0, 0); });

        for (int i = 0; i < show.getNumRackNodes(); ++i)
            if (auto n = show.getRackNode (i); n.isPlugin())
            {
                auto id = n.getId();
                bypassMenu.addItem (n.getName(), [this, id] { addAction (rc::macros::bypass, id, "toggle"); });
            }
        if (bypassMenu.getNumItems() == 0)
            bypassMenu.addItem (ui::text ("Aucun plugin dans le rack"), false, false, [] {});

        clickMenu.addItem (ui::text ("Activer"), [this] { addAction (rc::macros::click, "on"); });
        clickMenu.addItem (ui::text ("Couper"), [this] { addAction (rc::macros::click, "off"); });
        clickMenu.addItem (ui::text ("Basculer"), [this] { addAction (rc::macros::click, "toggle"); });

        for (int i = 0; i < show.getNumRackNodes(); ++i)
        {
            auto n = show.getRackNode (i);
            auto id = n.getId();
            auto list = engine.getParameters (id);
            if (list.isEmpty() || id == nodeId)
                continue;

            juce::PopupMenu sub;
            for (auto* p : list)
            {
                auto paramId = ShowEngine::getParameterId (*p);
                auto current = p->getValue();
                sub.addItem (engine.getParameterDisplayName (id, *p),
                             [this, id, paramId, current] { addAction (rc::macros::param, id, paramId, current); });
            }
            params.addSubMenu (n.getName(), sub);
        }

        menu.addSubMenu ("Transport", transport);
        menu.addItem (ui::text ("Aller à la partie…"), [this] { addAction (rc::macros::part, 1); });
        menu.addItem (ui::text ("Aller à l'entrée de la setlist…"), [this] { addAction (rc::macros::entry, 1); });
        menu.addSubMenu (ui::text ("Rappeler un snapshot"), snapshots);
        menu.addSubMenu (ui::text ("Envoyer MIDI (sortie du module)"), midiMenu);
        menu.addSubMenu (ui::text ("Bypass d'un plugin"), bypassMenu);
        menu.addSubMenu (ui::text ("Clic"), clickMenu);
        menu.addItem (ui::text ("Panique"), [this] { addAction (rc::macros::panic); });
        menu.addSubMenu (ui::text ("Régler un paramètre"), params);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addActionButton));
    }

    void startKeyCapture()
    {
        capture.setVisible (true);
        capture.setWantsKeyboardFocus (true);
        capture.grabKeyboardFocus();
    }

    //==========================================================================
    void refresh()
    {
        auto n = node();
        if (! n.isValid())
            return;

        const juce::ScopedValueSetter<bool> guard (refreshing, true);

        title.setText (ui::text ("Macro : ") + n.getName(), juce::dontSendNotification);

        auto key = n.state[rc::ids::keyTrigger].toString();
        keyValue.setText (key.isNotEmpty() ? key : ui::text ("(aucune)"), juce::dontSendNotification);

        auto type = n.state[rc::ids::midiTrigger].toString();
        midiTypeBox.setSelectedId (type == "note" ? 2 : type == "cc" ? 3 : type == "pc" ? 4 : 1, juce::dontSendNotification);
        midiNumber.setValue ((int) n.state[rc::ids::triggerNumber], juce::dontSendNotification);
        midiChannelBox.setSelectedId ((int) n.state[rc::ids::triggerChannel] + 1, juce::dontSendNotification);
        midiNumber.setEnabled (type.isNotEmpty() && type != "none");
        midiChannelBox.setEnabled (midiNumber.isEnabled());

        // Actions : reconstruites quand la liste (ou une valeur) change
        juce::String signature;
        for (int i = 0; i < numActions(); ++i)
            signature << action (i).toXmlString().hashCode64() << ";";

        if (signature != actionsSignature)
        {
            actionsSignature = signature;
            actionsContent.rows.clear();

            for (int i = 0; i < numActions(); ++i)
                actionsContent.addAndMakeVisible (actionsContent.rows.add (new ActionRow (*this, i)));

            layoutRows();
        }
    }

    void layoutRows()
    {
        auto width = juce::jmax (200, actionsViewport.getWidth() - actionsViewport.getScrollBarThickness());
        int y = 0;

        for (auto* row : actionsContent.rows)
        {
            row->setBounds (0, y, width, 36);
            y += 40;
        }

        actionsContent.setSize (width, juce::jmax (y, 30));
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override  { triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override               { triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override        { triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override                { triggerAsyncUpdate(); }

    void handleAsyncUpdate() override
    {
        // Pas pendant qu'on règle une valeur à la souris : la ligne serait reconstruite sous le curseur.
        for (auto* row : actionsContent.rows)
            if (row->value.isMouseButtonDown())
                return;

        refresh();
    }

    //==========================================================================
    ShowEngine& engine;
    const juce::String nodeId;
    juce::ValueTree listened;
    juce::String actionsSignature;
    bool refreshing = false;

    juce::Label title, triggersLabel, actionsLabel, keyLabel, keyValue, midiLabel, midiHint;
    juce::TextButton keyButton, keyClearButton, testButton, addActionButton;
    juce::ComboBox midiTypeBox, midiChannelBox;
    juce::Slider midiNumber;
    juce::Viewport actionsViewport;
    ActionsContent actionsContent;
    KeyCapture capture;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MacroEditor)
};
