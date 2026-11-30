# Raclette : notes pour Claude

Application de scène (live) : page Show façon Studio One + rack de nodes façon Gig Performer.
C++20, **JUCE 8** uniquement, CMake. Cibles : Windows (Visual Studio 2026, preset `windows-2026`)
et macOS Apple Silicon (preset `macos`). Le README décrit toutes les fonctions : le lire d'abord.

## Échanges avec l'utilisateur
- Logiciel libre (AGPLv3, fichier LICENSE), non commercial. Releases : tag `v…` -> `.github/workflows/release.yml`
  (Windows avec ASIO téléchargé, macOS universel) ; la version du tag = `project(Raclette VERSION …)`.
- Toujours répondre **en français**. Textes de l'interface en français.
- L'utilisateur compile lui-même et renvoie les erreurs du compilateur (MSVC, messages en français).
- Après une modification : mettre à jour le README (fonctions, raccourcis, points connus) et
  `CMakeLists.txt` (chaque nouveau fichier source y est listé).

## Préférences déjà exprimées
- Valeurs MIDI affichées de **0 à 127** (PC, CC, notes) ; seuls les canaux vont de 1 à 16.
- Cases « Snap. » des snapshots décochées par défaut (opt-in par paramètre).
- Deux bypass distincts conservés : « Bypass (plugin) » et « Bypass ».
- Pas de déchargement automatique des plugins en RAM : seulement l'« arrêt forcé », manuel.
- Raccourcis de jeu actifs partout, sauf dans les fenêtres d'options.

## Conventions de code
- Chaînes non ASCII : toujours `ui::text ("…")` (UI/Strings.h), ou `juce::String::fromUTF8`.
- Nom de l'application : `app::name()` (App/AppInfo.h), jamais « Raclette » en dur dans un texte visible.
- Espace de noms du projet : `rc::` (ancien nom du projet : LiveStage, à ne plus utiliser). Fichiers :
  shows `.rcshow`, blueprints `.rcblueprint` ; les anciens `.lsshow` / `.lsblueprint` restent lisibles.
  Emplacements des fichiers : fonctions `app::…Folder()` (réglables dans Fichier › Préférences).
- Modèle : un `juce::ValueTree` (Model/Show.h) est la seule source de vérité, avec UndoManager.
  Toute modification passe par le modèle ; `beginNewTransaction()` avant une action utilisateur.
- `ShowEngine` compile le modèle en un `CompiledShow` immuable, publié au thread audio sous SpinLock.
  Rien de bloquant sur le thread audio (pas d'allocation, pas de verrou bloquant).
- `ShowGraph` (AudioProcessorGraph) : gains console entrée → transport + LFO + graphe → gains sortie.
- Nodes du rack : `nodes::BasicNode`, modules `modules::ModuleNode` (Engine/Modules.h), plugins
  enveloppés dans `nodes::PluginNode`. Chaque processeur du graphe est créé via
  `metering::makeMetered<T>` (Engine/Metering.h) pour animer les câbles.
- Broches MIDI : canal −1 ; entrées / sorties MIDI en plus d'un module : −2, −3… (`rack::extraMidiChannel`),
  reprises par des nodes « prise » invisibles (`MidiTapNode`, `MidiInputTapNode`, Engine/Modules.h).
- Arrêt forcé (`forcedStop`) : propriété du modèle, jamais un paramètre ; non annulable. La node est
  remplacée par `nodes::StoppedNode` (passe-plat) ; `capturePluginState` l'ignore.
- JUCE 8 : `createEditorIfNeeded()` (pas `createEditor()`, privé) ; appeler
  `processor.editorBeingDeleted (editor)` avant de détruire un éditeur.
- API JUCE à éviter (n'existent pas ou diffèrent dans cette version) :
  `PopupMenu::addSectionHeading` (→ `addSectionHeader`), `MessageBoxOptions::withButton`
  (→ `AlertWindow::showOkCancelBox` + `ModalCallbackFunction::create`).
- Ne pas appeler `getOrCreateChildWithName` sur un ValueTree `const` : copier le handle d'abord.

## Carte des fichiers
- `Source/App` : AppEngine (réglages, moteurs), AppInfo (nom, dossiers).
- `Source/Model` : Show (show, chansons, pistes, rack, snapshots, LFO, automation), BlueprintLibrary.
- `Source/Engine` : ShowEngine, ShowGraph, AudioEngine, Nodes, PluginNode, Modules,
  SequencerModules, MidiToolModules, SampleLauncher, Recording, PluginScanner (hors processus), Macros, Metering.
- `Source/UI` : MainComponent (onglets, menus, commandes), TimelineView, MidiEditor, RackView,
  ConsoleView, LfoView, BlueprintsView, PreferencesView, LiveView, éditeurs de modules
  (dont SampleLauncherEditor), NodeColours (couleurs des nodes, sélecteur).
- `Tests` : tests C++ purs (MusicalTime), sans JUCE.
