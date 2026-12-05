#pragma once

#include "../App/AppEngine.h"
#include "TransportBar.h"
#include "StatusBar.h"
#include "Commands.h"
#include "../Model/LiveLayout.h"
#include "LiveWidgets.h"

class LiveWindow;

/** Disposition générale : menus, transport, onglets, barre d'état.
    Gère aussi les fichiers (nouveau, ouvrir, enregistrer) et les raccourcis. */
class MainComponent : public juce::Component,
                      public juce::MenuBarModel,
                      public juce::ApplicationCommandTarget,
                      private juce::ChangeListener
{
public:
    explicit MainComponent (AppEngine&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int menuIndex, const juce::String& menuName) override;
    void menuItemSelected (int menuItemID, int topLevelMenuIndex) override;

    // ApplicationCommandTarget : commandes de jeu (raccourcis réaffectables)
    juce::ApplicationCommandTarget* getNextCommandTarget() override    { return nullptr; }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // raccourcis modifiés : mémorisés
    void toggleLiveWindow();

    enum MenuIds { newShow = 1, openShow, saveShow, saveShowAs, undo, redo, collectMedia, panicMenu, liveMode, preferences, editLayouts,
                   firstLayout = 1000 };

    void doNew();
    void doOpen();
    void doSave();
    void doSaveAs();
    void doUndo();
    void doRedo();
    void showError (const juce::String& message);

    AppEngine&             appEngine;
    ShowEngine&            showEngine;
    juce::ApplicationCommandManager commands;   // avant les onglets : ils l'utilisent, il leur survit

    /** Touches des macros : avant les raccourcis (une macro peut reprendre une touche). */
    struct MacroKeys : public juce::KeyListener
    {
        explicit MacroKeys (ShowEngine& e) : engine (e) {}
        bool keyPressed (const juce::KeyPress& key, juce::Component*) override   { return engine.triggerMacrosForKey (key); }
        ShowEngine& engine;
    };

    MacroKeys macroKeys { showEngine };
    std::unique_ptr<LiveWindow> liveWindow;
    juce::MenuBarComponent menuBar { this };
    TransportBar           transportBar;
    juce::TabbedComponent  tabs { juce::TabbedButtonBar::TabsAtTop };
    StatusBar              statusBar;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::DialogWindow> preferencesWindow;
    void showPreferences();

    juce::SharedResourcePointer<rc::LiveLayoutLibrary> liveLayouts;   // gardée en vie : layouts partagés, enregistrement différé
    juce::SharedResourcePointer<live::Countdown> countdown;            // décompte de la vue Live (raccourcis)
    juce::Component::SafePointer<juce::DialogWindow> layoutsWindow;
    void showLayoutEditor();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
