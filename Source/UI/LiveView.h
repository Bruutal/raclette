#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../App/AppInfo.h"
#include "../Engine/ShowEngine.h"
#include "../Model/LiveLayout.h"
#include "LiveWidgets.h"
#include "Commands.h"
#include "Strings.h"

/**
    Mode Live : affichage plein écran pour la scène.

    Le contenu vient du layout actif (Affichage › Layouts Live…) : des widgets placés librement
    (chanson en cours, partie, position, pulsations, partie et chanson suivantes, timeline…).
    Le layout « Par défaut » reproduit la vue d'origine. Une modification faite dans l'éditeur
    de layouts apparaît ici en direct.

    Tous les raccourcis restent actifs. F11 (par défaut) ou le bouton « Quitter » en sort.
*/
class LiveView : public juce::Component,
                 private juce::ChangeListener,
                 private juce::Timer
{
public:
    explicit LiveView (ShowEngine& e) : surface (e, false)
    {
        addAndMakeVisible (surface);
        surface.setLayout (library->getActiveLayout());
        library->addChangeListener (this);

        setWantsKeyboardFocus (true);
        startTimerHz (60);
    }

    ~LiveView() override   { library->removeChangeListener (this); }

    void resized() override   { surface.setBounds (getLocalBounds()); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        // Layout actif changé (menu, raccourci, éditeur), ou relu
        auto active = library->getActiveLayout();
        surface.setLayout (active.isValid() ? active : library->getLayout ({}));
    }

    void timerCallback() override   { surface.tick(); }

    juce::SharedResourcePointer<rc::LiveLayoutLibrary> library;
    live::Surface surface;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveView)
};

//==============================================================================
/** Fenêtre plein écran du mode Live. */
class LiveWindow : public juce::DocumentWindow
{
public:
    explicit LiveWindow (ShowEngine& engine)
        : DocumentWindow (app::name() + " Live", rc::layout::defaultBackground, 0)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (0);
        setContentOwned (new LiveView (engine), false);
        ui::commands::attachTo (*this);

        setVisible (true);
        juce::Desktop::getInstance().setKioskModeComponent (this, false);

        if (auto* content = getContentComponent())
            content->grabKeyboardFocus();
    }

    ~LiveWindow() override
    {
        juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
        ui::commands::detachFrom (*this);
    }

    void closeButtonPressed() override   { ui::commands::invoke (ui::commands::toggleLive); }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveWindow)
};
