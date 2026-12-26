# Raclette : notes pour Claude

Application de scène (live) : page Show façon Studio One + rack de nodes façon Gig Performer.
C++20, **JUCE 8** uniquement, CMake. Cibles : Windows (Visual Studio 2026, preset `windows-2026`)
et macOS Apple Silicon (preset `macos`). Le README décrit toutes les fonctions : le lire d'abord.

## Échanges avec l'utilisateur
- Logiciel libre (AGPLv3, fichier LICENSE), non commercial. Releases : tag `v…` -> `.github/workflows/release.yml`
  (Windows avec ASIO téléchargé, macOS universel) ; la version du tag = `project(Raclette VERSION …)`.
- Toujours répondre **en français**. Textes de l'interface écrits en français dans le code, traduits en
  anglais par `Resources/Translations/en.txt` (langue : auto = celle du système, ou choix dans les Préférences).
- L'utilisateur compile lui-même et renvoie les erreurs du compilateur (MSVC, messages en français).
- Après une modification : mettre à jour les deux README (`README.md` en anglais, `README.fr.md` en
  français : fonctions, raccourcis, points connus), `Resources/Translations/en.txt` (chaque nouveau
  texte visible) et `CMakeLists.txt` (chaque nouveau fichier source y est listé).

## Préférences déjà exprimées
- Valeurs MIDI affichées de **0 à 127** (PC, CC, notes) ; seuls les canaux vont de 1 à 16.
- Cases « Snap. » des snapshots décochées par défaut (opt-in par paramètre).
- Deux bypass distincts conservés : « Bypass (plugin) » et « Bypass ».
- Pas de déchargement automatique des plugins en RAM : seulement l'« arrêt forcé », manuel.
- Raccourcis de jeu actifs partout, sauf dans les fenêtres d'options.

## Conventions de code
- Tout texte visible passe par `ui::text ("…")` (UI/Strings.h) ou `rc::tr ("…")` (moteur, modèle ;
  App/Translation.h), qui le traduisent : jamais de littéral affiché en dur. Ajouter sa traduction dans
  `en.txt`, clé recopiée exactement (espaces compris). Une clé = une seule traduction : éviter qu'un
  même texte français ait deux sens (ex. « Enregistrer » = Save ; le paramètre de l'enregistreur est
  « Enregistrement »). Noms de dossiers et de fichiers créés : non traduits (`fromUTF8`).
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
- `Source/App` : AppEngine (réglages, moteurs), AppInfo (nom, dossiers), Translation (langue de l'interface), CrashReport (rapports de plantage : `app::crash::note` pour les événements).
- `Resources/Translations/en.txt` : table français -> anglais, intégrée (BinaryData `RacletteData`).
- `Source/Model` : Show (show, chansons, pistes, rack, snapshots, LFO, automation), BlueprintLibrary,
  LiveLayout (layouts de la vue Live : widgets en % de l'écran, fichiers .rclayout, bibliothèque partagée).
- `Source/Engine` : ShowEngine, ShowGraph, AudioEngine, Nodes, PluginNode, Modules,
  SequencerModules, MidiToolModules, SampleLauncher, MidiPorts (nodes Entrées / Sorties MIDI : une
  broche par appareil), HardwareModules (modules hardware : ports au choix, câbles cachés vers les
  nodes fixes, posés dans ShowEngine::syncRack), Recording, PluginScanner (hors processus), Macros, Metering.
- `Source/UI` : Theme (palette `ui::theme::palette()`, police Inter, LookAndFeel par défaut ; `PluginLookAndFeel` pour les
  fenêtres des modules, posé par RackView::PluginWindow, fond `ui::theme::paintPanel` ; couleurs
  des vues à prendre dans la palette, pas en dur), Icons (icônes Lucide de Resources/Icons :
  `ui::icons::set (bouton, "nom")`, dessinées par le thème ; ajouter le .svg puis reconfigurer CMake),
  WindowLayering (fenêtres de nodes : au-dessus de la fenêtre principale, ordre figé sauf `ui::layering::raise`), MainComponent (onglets, menus, commandes), TimelineView, MidiEditor, RackView,
  ConsoleView, LfoView, BlueprintsView, PreferencesView, LiveView
  (rendu du layout actif), LiveWidgets (widgets, surface), LiveLayoutEditor (éditeur de layouts),
  LiveTextEditor (texte à balises et variables), éditeurs de modules
  (dont SampleLauncherEditor ; SampleWaveEditor : décalage et enveloppe d'un sample), ParameterText
  (valeur de paramètre saisie au clavier), Dialogs (askForText, askForValues), NodeColours (couleurs des nodes, sélecteur).
- `Tests` : tests C++ purs (MusicalTime), sans JUCE.
