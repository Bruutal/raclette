#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "../Engine/ShowEngine.h"
#include "../Engine/Modules.h"
#include "Strings.h"

/**
    Couleurs des nodes du rack : couleur par défaut de chaque type, couleur choisie par
    l'utilisateur (propriété « colour » de la node, annulable), et le sélecteur de couleur.
*/
namespace ui::nodeColours
{
    inline const juce::Colour io          (0xff6e6e6e);
    inline const juce::Colour click       (0xff8d6e63);
    inline const juce::Colour track       (0xff3d7ab8);
    inline const juce::Colour plugin      (0xff7e57c2);
    inline const juce::Colour module      (0xff00897b);
    inline const juce::Colour midiModule  (0xffc62828);   // catégorie MIDI : rouge par défaut
    inline const juce::Colour samplePad   (0xffff8f00);
    inline const juce::Colour missing     (0xffc0392b);

    /** Couleur par défaut d'une node, selon son type. */
    inline juce::Colour defaultFor (const rc::RackNode& node)
    {
        auto type = node.getType();

        if (type == rc::rack::plugin)   return plugin;
        if (type == rc::rack::track)    return track;
        if (type == rc::rack::click)    return click;

        if (type == rc::rack::module)
        {
            if (rc::modules::isHardwareModule (node.getModuleType()))  return io;   // comme les entrées / sorties fixes
            if (rc::modules::isMidiModule (node.getModuleType()))   return midiModule;
            if (node.getModuleType() == rc::modules::sampleLauncher)  return samplePad;
            return module;
        }

        return io;
    }

    /** Couleur affichée : celle choisie, sinon celle du type. */
    inline juce::Colour of (const rc::RackNode& node)
    {
        return node.hasCustomColour() ? node.getCustomColour() : defaultFor (node);
    }

    //==========================================================================
    /** Sélecteur de couleur pour une ou plusieurs nodes : appliqué en direct, une seule étape
        d'annulation pour tout le réglage. */
    class Picker : public juce::Component,
                   private juce::ChangeListener
    {
    public:
        Picker (ShowEngine& e, juce::StringArray ids) : engine (e), nodeIds (std::move (ids))
        {
            auto first = engine.getShow().getRackNodeById (nodeIds[0]);
            selector.setCurrentColour (first.isValid() ? of (first) : module, juce::dontSendNotification);
            selector.addChangeListener (this);
            addAndMakeVisible (selector);

            // Quelques teintes prêtes à l'emploi
            const juce::Colour presets[] = { juce::Colour (0xffc62828), juce::Colour (0xffef6c00), juce::Colour (0xffff8f00),
                                             juce::Colour (0xfffdd835), juce::Colour (0xff43a047), juce::Colour (0xff00897b),
                                             juce::Colour (0xff1e88e5), juce::Colour (0xff3949ab), juce::Colour (0xff7e57c2),
                                             juce::Colour (0xffd81b60), juce::Colour (0xff6d4c41), juce::Colour (0xff607d8b) };

            for (auto c : presets)
            {
                auto* b = swatches.add (new juce::TextButton());
                b->setColour (juce::TextButton::buttonColourId, c);
                b->onClick = [this, c] { selector.setCurrentColour (c); };
                addAndMakeVisible (b);
            }

            resetButton.setButtonText (ui::text ("Couleur par défaut"));
            resetButton.onClick = [this]
            {
                begin();
                for (auto& id : nodeIds)
                    if (auto node = engine.getShow().getRackNodeById (id); node.isValid())
                        node.clearCustomColour();

                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
            };
            addAndMakeVisible (resetButton);

            setSize (300, 360);
        }

        ~Picker() override   { selector.removeChangeListener (this); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (8);
            resetButton.setBounds (r.removeFromBottom (26));
            r.removeFromBottom (6);

            auto row = r.removeFromBottom (24);
            auto w = row.getWidth() / juce::jmax (1, swatches.size());
            for (auto* b : swatches)
                b->setBounds (row.removeFromLeft (w).reduced (1));

            r.removeFromBottom (6);
            selector.setBounds (r);
        }

        /** Ouvre le sélecteur dans une bulle, près de la souris. */
        static void launch (ShowEngine& engine, const juce::StringArray& nodeIds)
        {
            if (nodeIds.isEmpty())
                return;

            auto mouse = juce::Desktop::getMousePosition();
            juce::CallOutBox::launchAsynchronously (std::make_unique<Picker> (engine, nodeIds),
                                                    juce::Rectangle<int> (mouse.x - 4, mouse.y - 4, 8, 8), nullptr);
        }

    private:
        void begin()
        {
            if (! transactionStarted)
                engine.getShow().getUndoManager().beginNewTransaction();
            transactionStarted = true;
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            begin();
            auto colour = selector.getCurrentColour().withAlpha (1.0f);

            for (auto& id : nodeIds)
                if (auto node = engine.getShow().getRackNodeById (id); node.isValid())
                    node.setCustomColour (colour);
        }

        ShowEngine& engine;
        juce::StringArray nodeIds;
        juce::ColourSelector selector { juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders };
        juce::OwnedArray<juce::TextButton> swatches;
        juce::TextButton resetButton;
        bool transactionStarted = false;
    };
}
