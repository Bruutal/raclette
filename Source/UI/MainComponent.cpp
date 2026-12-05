#include "MainComponent.h"
#include "../App/AppInfo.h"
#include "ShowView.h"
#include "TimelineView.h"
#include "RackView.h"
#include "ConsoleView.h"
#include "AudioSettingsView.h"
#include "PluginsView.h"
#include "ShortcutsView.h"
#include "LiveView.h"
#include "LiveLayoutEditor.h"
#include "LfoView.h"
#include "BlueprintsView.h"
#include "PreferencesView.h"
#include "Strings.h"

namespace
{
    // Shows : .rcshow ; ceux d'avant le renommage en Raclette (.lsshow) s'ouvrent toujours.
    const juce::String showFilePattern ("*.rcshow;*.lsshow");
}

MainComponent::MainComponent (AppEngine& e)
    : appEngine (e),
      showEngine (e.getShowEngine()),
      transportBar (e.getShowEngine()),
      statusBar (e)
{
    // Commandes de jeu et raccourcis (réaffectables, mémorisés)
    ui::commands::manager() = &commands;
    ui::commands::macroKeys() = &macroKeys;
    addKeyListener (&macroKeys);
    commands.registerAllCommandsForTarget (this);
    commands.setFirstCommandTarget (this);

    if (auto xml = appEngine.getSettings().getXmlValue ("keyMappings"))
        commands.getKeyMappings()->restoreFromXml (*xml);

    commands.getKeyMappings()->addChangeListener (this);
    addKeyListener (commands.getKeyMappings());   // les touches remontent ici depuis tous les onglets

    auto tabColour = findColour (juce::ResizableWindow::backgroundColourId);

    tabs.addTab ("Show",     tabColour, new ShowView (showEngine),     true);
    tabs.addTab ("Timeline", tabColour, new TimelineView (showEngine), true);

    tabs.addTab ("Rack",     tabColour, new RackView (showEngine),     true);

    tabs.addTab ("Console",  tabColour, new ConsoleView (showEngine),  true);
    tabs.addTab ("LFO",      tabColour, new LfoView (showEngine),      true);
    tabs.addTab ("Blueprints", tabColour, new BlueprintsView(),        true);

    tabs.addTab ("Audio / MIDI", tabColour, new AudioSettingsView (appEngine), true);
    tabs.addTab ("Plugins",      tabColour, new PluginsView (appEngine),       true);
    tabs.addTab (ui::text ("Raccourcis"),   tabColour, new ShortcutsView (commands),      true);

   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (this);    // barre de menus native macOS
   #else
    addAndMakeVisible (menuBar);
   #endif

    addAndMakeVisible (transportBar);
    addAndMakeVisible (tabs);
    addAndMakeVisible (statusBar);

    setWantsKeyboardFocus (true);
    setSize (1280, 800);
}

MainComponent::~MainComponent()
{
    if (layoutsWindow != nullptr)
        delete layoutsWindow.getComponent();   // l'éditeur utilise le moteur du show

    liveWindow = nullptr;
    commands.getKeyMappings()->removeChangeListener (this);
    removeKeyListener (commands.getKeyMappings());
    tabs.clearTabs();                    // les vues (éditeur MIDI, plugins) se détachent des raccourcis
    removeKeyListener (&macroKeys);
    ui::commands::manager() = nullptr;
    ui::commands::macroKeys() = nullptr;

   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
   #endif
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
}

void MainComponent::resized()
{
    auto area = getLocalBounds();

   #if ! JUCE_MAC
    menuBar.setBounds (area.removeFromTop (24));
   #endif

    transportBar.setBounds (area.removeFromTop (48));
    statusBar.setBounds (area.removeFromBottom (24));
    tabs.setBounds (area);
}

//==============================================================================
// Raccourcis. Ils ne s'appliquent que si aucun champ texte n'a le focus
// (un TextEditor consomme lui-même les touches qu'il utilise).
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // (Transport, clic, panique, mode Live : commandes réaffectables, voir getCommandInfo.)
    auto cmd = juce::ModifierKeys::commandModifier;   // Ctrl sous Windows, Cmd sous macOS

    if (key == juce::KeyPress ('s', cmd, 0))                               { doSave(); return true; }
    if (key == juce::KeyPress ('s', cmd | juce::ModifierKeys::shiftModifier, 0)) { doSaveAs(); return true; }
    if (key == juce::KeyPress ('o', cmd, 0))                               { doOpen(); return true; }
    if (key == juce::KeyPress ('n', cmd, 0))                               { doNew(); return true; }
    if (key == juce::KeyPress ('z', cmd, 0))                               { doUndo(); return true; }
    if (key == juce::KeyPress ('z', cmd | juce::ModifierKeys::shiftModifier, 0)
         || key == juce::KeyPress ('y', cmd, 0))                           { doRedo(); return true; }

    return false;
}

//==============================================================================
juce::StringArray MainComponent::getMenuBarNames()
{
    return { ui::text ("Fichier"), ui::text ("Édition"), ui::text ("Affichage") };
}

juce::PopupMenu MainComponent::getMenuForIndex (int menuIndex, const juce::String&)
{
    juce::PopupMenu menu;
    auto& um = showEngine.getShow().getUndoManager();

    if (menuIndex == 0)
    {
        menu.addItem (newShow,    ui::text ("Nouveau show"));
        menu.addItem (openShow,   ui::text ("Ouvrir…"));
        menu.addSeparator();
        menu.addItem (saveShow,   ui::text ("Enregistrer"));
        menu.addItem (saveShowAs, ui::text ("Enregistrer sous…"));
        menu.addSeparator();
        menu.addItem (collectMedia, ui::text ("Rassembler les médias…"));
        menu.addSeparator();
        menu.addItem (preferences, ui::text ("Préférences…"));
    }
    else if (menuIndex == 1)
    {
        menu.addItem (undo, ui::text ("Annuler"),  um.canUndo());
        menu.addItem (redo, ui::text ("Rétablir"), um.canRedo());
        menu.addSeparator();
        menu.addItem (panicMenu, ui::text ("Panique"));
    }
    else if (menuIndex == 2)
    {
        menu.addItem (liveMode, ui::text ("Mode Live (plein écran)"));
        menu.addItem (editLayouts, ui::text ("Layouts Live…"));
        menu.addSeparator();
        menu.addSectionHeader (ui::text ("Layout utilisé en live"));

        auto& entries = liveLayouts->getLayouts();
        auto active = liveLayouts->getActiveFile();

        for (size_t i = 0; i < entries.size(); ++i)
            menu.addItem (firstLayout + (int) i, entries[i].name, true, entries[i].file == active);
    }

    return menu;
}

void MainComponent::menuItemSelected (int menuItemID, int)
{
    switch (menuItemID)
    {
        case newShow:    doNew();    break;
        case openShow:   doOpen();   break;
        case saveShow:   doSave();   break;
        case saveShowAs: doSaveAs(); break;
        case undo:       doUndo();   break;
        case redo:       doRedo();   break;
        case panicMenu:  showEngine.panic(); break;
        case liveMode:   toggleLiveWindow(); break;
        case preferences: showPreferences(); break;
        case editLayouts: showLayoutEditor(); break;
        case collectMedia:
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                    ui::text ("Rassembler les médias"), showEngine.collectMedia());
            break;
        default:
            if (menuItemID >= firstLayout)
            {
                auto& entries = liveLayouts->getLayouts();
                auto index = (size_t) (menuItemID - firstLayout);

                if (index < entries.size())
                    liveLayouts->setActive (entries[index].file);
            }
            break;
    }
}

//==============================================================================
void MainComponent::showLayoutEditor()
{
    if (layoutsWindow != nullptr)
    {
        layoutsWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new live::LayoutEditor (showEngine));
    options.dialogTitle = ui::text ("Layouts Live");
    options.dialogBackgroundColour = findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = false;   // Échap : désélectionner
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.useBottomRightCornerResizer = false;
    options.componentToCentreAround = this;

    layoutsWindow = options.launchAsync();

    if (layoutsWindow != nullptr)
        layoutsWindow->setResizeLimits (900, 560, 10000, 10000);
}

//==============================================================================
void MainComponent::showPreferences()
{
    if (preferencesWindow != nullptr)
    {
        preferencesWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new PreferencesView());
    options.dialogTitle = ui::text ("Préférences");
    options.dialogBackgroundColour = findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;

    preferencesWindow = options.launchAsync();
}

//==============================================================================
void MainComponent::doNew()
{
    // À ajouter plus tard : proposer d'enregistrer les modifications en cours.
    showEngine.newShow (false);
    appEngine.rememberShowFile ({});
}

void MainComponent::doOpen()
{
    auto start = showEngine.getShowFile() != juce::File() ? showEngine.getShowFile() : app::projectsFolder();

    chooser = std::make_unique<juce::FileChooser> (ui::text ("Ouvrir un show"), start, showFilePattern);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file == juce::File())
                                  return;

                              if (showEngine.loadShow (file))
                                  appEngine.rememberShowFile (file);
                              else
                                  showError (ui::text ("Impossible d'ouvrir ") + file.getFileName());
                          });
}

void MainComponent::doSave()
{
    auto file = showEngine.getShowFile();

    if (file == juce::File())
    {
        doSaveAs();
        return;
    }

    if (showEngine.saveShow (file))
        appEngine.rememberShowFile (file);
    else
        showError (ui::text ("Impossible d'enregistrer ") + file.getFileName());
}

void MainComponent::doSaveAs()
{
    auto start = showEngine.getShowFile();
    if (start == juce::File())
    {
        app::projectsFolder().createDirectory();
        start = app::projectsFolder().getChildFile (juce::File::createLegalFileName (showEngine.getShow().getName()) + ".rcshow");
    }

    chooser = std::make_unique<juce::FileChooser> (ui::text ("Enregistrer le show"), start, showFilePattern);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode
                            | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file == juce::File())
                                  return;

                              file = file.withFileExtension ("rcshow");

                              if (showEngine.saveShow (file))
                                  appEngine.rememberShowFile (file);
                              else
                                  showError (ui::text ("Impossible d'enregistrer ") + file.getFileName());
                          });
}

//==============================================================================
// Commandes de jeu
//==============================================================================
void MainComponent::getAllCommands (juce::Array<juce::CommandID>& ids)
{
    using namespace ui::commands;
    ids.addArray ({ playStop, stop, goToSongStart, previousSong, nextSong, previousPart, nextPart,
                    toggleClick, toggleRecord, panic, toggleLive, nextLiveLayout,
                    countdownStartPause, countdownReset });
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace ui::commands;
    auto cmd = juce::ModifierKeys::commandModifier;
    const juce::String transport ("Transport");

    switch (id)
    {
        case playStop:
            info.setInfo (ui::text ("Lecture / arrêt"), {}, transport, 0);
            info.addDefaultKeypress (juce::KeyPress::spaceKey, {});
            break;
        case stop:
            info.setInfo (ui::text ("Arrêt"), {}, transport, 0);
            break;
        case goToSongStart:
            info.setInfo (ui::text ("Début de la chanson"), {}, transport, 0);
            info.addDefaultKeypress (juce::KeyPress::homeKey, {});
            break;
        case previousSong:
            info.setInfo (ui::text ("Chanson précédente"), {}, transport, 0);
            info.addDefaultKeypress (juce::KeyPress::pageUpKey, {});
            break;
        case nextSong:
            info.setInfo (ui::text ("Chanson suivante"), {}, transport, 0);
            info.addDefaultKeypress (juce::KeyPress::pageDownKey, {});
            break;
        case previousPart:
            info.setInfo (ui::text ("Partie précédente"), {}, transport, 0);
            info.addDefaultKeypress (juce::KeyPress::leftKey, cmd);
            break;
        case nextPart:
            info.setInfo (ui::text ("Partie suivante"), {}, transport, 0);
            info.addDefaultKeypress (juce::KeyPress::rightKey, cmd);
            break;
        case toggleClick:
            info.setInfo (ui::text ("Clic (activer / couper)"), {}, ui::text ("Clic"), 0);
            info.addDefaultKeypress ('k', {});
            break;
        case toggleRecord:
            info.setInfo (ui::text ("Mode enregistrement"), {}, transport, 0);
            info.addDefaultKeypress ('r', cmd);
            break;
        case panic:
            info.setInfo (ui::text ("Panique"), {}, ui::text ("Sécurité"), 0);
            info.addDefaultKeypress (juce::KeyPress::escapeKey, {});
            break;
        case toggleLive:
            info.setInfo (ui::text ("Mode Live (plein écran)"), {}, ui::text ("Affichage"), 0);
            info.addDefaultKeypress (juce::KeyPress::F11Key, {});
            break;
        case nextLiveLayout:
            info.setInfo (ui::text ("Layout Live suivant"), {}, ui::text ("Affichage"), 0);
            info.addDefaultKeypress (juce::KeyPress::F11Key, juce::ModifierKeys::shiftModifier);
            break;
        case countdownStartPause:
            info.setInfo (ui::text ("Décompte : démarrer / pause"), {}, ui::text ("Décompte"), 0);
            break;
        case countdownReset:
            info.setInfo (ui::text ("Décompte : réinitialiser"), {}, ui::text ("Décompte"), 0);
            break;
        default:
            break;
    }
}

bool MainComponent::perform (const InvocationInfo& invocation)
{
    using namespace ui::commands;

    // Source de la commande : sert aux doubles appuis des sorties de boucle.
    auto source = invocation.invocationMethod == InvocationInfo::fromKeyPress ? ShowEngine::Source::keyboard
                                                                              : ShowEngine::Source::interface;

    switch (invocation.commandID)
    {
        case playStop:       showEngine.togglePlay (source); break;
        case stop:           showEngine.stop (source); break;
        case goToSongStart:  showEngine.setPositionInSong (showEngine.getFocusedSong(), 0.0); break;
        case previousSong:   showEngine.previousSong(); break;
        case nextSong:       showEngine.nextSong (source); break;
        case previousPart:   showEngine.previousPart(); break;
        case nextPart:       showEngine.nextPart (source); break;
        case toggleClick:    showEngine.setClickEnabled (! showEngine.isClickEnabled()); break;
        case toggleRecord:   showEngine.setRecordEnabled (! showEngine.isRecordEnabled()); break;
        case panic:          showEngine.panic(); break;
        case toggleLive:     toggleLiveWindow(); break;
        case nextLiveLayout: liveLayouts->selectNext(); break;
        case countdownStartPause: countdown->toggle(); break;
        case countdownReset:      countdown->reset(); break;
        default:             return false;
    }

    return true;
}

void MainComponent::toggleLiveWindow()
{
    if (liveWindow == nullptr)
    {
        liveWindow = std::make_unique<LiveWindow> (showEngine);
        return;
    }

    // Différé : la commande peut venir de la fenêtre Live elle-même (bouton, touche).
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
        {
            safe->liveWindow = nullptr;
            safe->grabKeyboardFocus();
        }
    });
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto xml = commands.getKeyMappings()->createXml (true))
        appEngine.getSettings().setValue ("keyMappings", xml.get());
}

void MainComponent::doUndo()   { showEngine.getShow().getUndoManager().undo(); }
void MainComponent::doRedo()   { showEngine.getShow().getUndoManager().redo(); }

void MainComponent::showError (const juce::String& message)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(), message);
}
