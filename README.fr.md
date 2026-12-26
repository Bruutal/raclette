[English](README.md) · **Français**

# **OUI c'est vibe codé, me faites pas chier**

Frustré que Presonu/Fender n'ait jamais ajouté l'automation à cette merveilleuse show page de Studio One, et insatisfait de la concurence (soit trop rigide, soit trop complexe, soit trop limitée), j'ai cédé aux sirènes de Claude et je lui ai demandé de développer le logiciel de mes rêves. Et comme j'aime prêter mes jouets, je vous présente le projet Raclette.

### A qui s'adresse Raclette ?
Aux musiciens de live qui ont besoin de :
- Backing tracks
- Traitements audio via VST
- Une automation milimétrée, basée sur une timeline façon Reaper & Co
- Un contrôle externe poussé via événements MIDI et/ou clavier
- Gérer des changements de tempo, de signature, de bouclage/répétition de samples
- Une gestion visuelle et intuitive des connexions entre les périphériques et les traitements
- Enregistrer une performance en multipistes

![Le rack : plugins, modules et câbles](docs/images/fr/rack.png)

![La timeline : parties, tempo, signatures](docs/images/fr/timeline.png)

![La page Show : bibliothèque, setlist, chanson et parties](docs/images/fr/show.png)

La suite c'est Claude qui l'a écrite, et c'est sûrement super intéressant.

# Raclette

Outil de scène hybride : show page façon Studio One (setlist, chansons, sections, timeline)
et rack de nodes façon Gig Performer. Basé sur **JUCE**, avec un moteur audio maison.
Windows (ASIO) et macOS (binaire universel Apple Silicon / Intel). Interface en français ou en anglais.

## Télécharger

Les versions prêtes à l'emploi pour Windows et macOS sont sur la page
[Releases](https://github.com/Bruutal/raclette/releases) : dézipper et lancer, sans installation. Le
fichier `LISEZMOI.txt` de chaque zip explique comment passer l'avertissement de sécurité au premier
lancement (les programmes ne sont pas signés par un certificat payant).

## Prérequis (pour compiler soi-même)

- Git et CMake (4.2 minimum avec Visual Studio 2026)
- **Windows** : Visual Studio 2026 (ou 2022) avec la charge de travail « Développement Desktop en C++ »
- **macOS** : Xcode 15 ou plus récent
- **Windows** : SDK ASIO de Steinberg dans `libs/asiosdk` (voir plus bas)

## Mise en place

### JUCE

Raclette n'utilise plus Tracktion Engine, seulement JUCE. Méthode recommandée :

```powershell
git submodule add https://github.com/juce-framework/JUCE.git libs/JUCE
git submodule update --init --recursive
```

**Transition** : tant que `libs/JUCE` n'existe pas, le build utilise le JUCE contenu dans l'ancien
sous-module `libs/tracktion_engine`. Votre installation actuelle compile donc telle quelle.
Une fois `libs/JUCE` ajouté, vous pouvez retirer l'ancien sous-module :

```powershell
git submodule deinit -f libs/tracktion_engine
git rm -f libs/tracktion_engine
```

Puis supprimez le dossier `build` et relancez `cmake --preset windows-2026`.

### ASIO (Windows)

Décompressez le SDK de Steinberg (https://www.steinberg.net/asiosdk) dans `libs/asiosdk`, de sorte
que `libs/asiosdk/common/iasiodrv.h` existe. Autre emplacement : `-DASIO_SDK_DIR=<chemin>`. Sans
ASIO : `-DRACLETTE_ENABLE_ASIO=OFF`. Le SDK n'est pas versionné (`.gitignore`) : les releases le
téléchargent elles-mêmes (voir **Publier une version**). Il est utilisé sous sa licence GPLv3.

## Compilation

Windows avec Visual Studio 2026 :
```powershell
cmake --preset windows-2026
cmake --build --preset windows-2026-debug
ctest --test-dir build\windows-2026 -C Debug --output-on-failure
.\build\windows-2026\Raclette_artefacts\Debug\Raclette.exe
```

Avec Visual Studio 2022 : mêmes commandes avec `windows` au lieu de `windows-2026`.

macOS (Apple Silicon) — sur un Mac avec Xcode et CMake installés :
```bash
cmake --preset macos -DCMAKE_OSX_ARCHITECTURES=arm64   # sans l'option : binaire universel arm64 + Intel
cmake --build --preset macos-release
open build/macos/Raclette_artefacts/Release/Raclette.app
```

## Publier une version

Tout se fait sur GitHub (`.github/workflows/release.yml`), sans rien compiler chez soi :

1. Choisir le numéro dans `CMakeLists.txt` : `project(Raclette VERSION 1.1.0)`, commiter, pousser.
2. Envoyer le tag correspondant (il doit être identique, sinon la release s'arrête avec un message) :
   ```powershell
   git tag v1.1.0
   git push origin v1.1.0
   ```
3. Attendre une vingtaine de minutes (onglet **Actions** du dépôt) : GitHub compile Windows (avec ASIO,
   SDK téléchargé chez Steinberg) et macOS (binaire universel), lance les tests, puis crée la release
   « Raclette 1.1.0 » avec `Raclette-1.1.0-windows.zip` et `Raclette-1.1.0-macos.zip`. Chaque zip
   contient le programme, `LICENSE.txt` et un `LISEZMOI.txt` / `README.txt` (premier lancement, licence).

Essai sans publier : **Actions › release › Run workflow** ; les zips sont téléchargeables en bas de
la page de l'exécution (« Artifacts »). Une release ratée se supprime sur GitHub (page de la
release › Delete), avec son tag : `git push --delete origin v1.1.0` puis `git tag -d v1.1.0`.

Les programmes ne sont pas signés par un certificat payant : avertissement SmartScreen (Windows) et
Gatekeeper (macOS) au premier lancement, expliqués dans le `LISEZMOI.txt`. Une release n'est visible
par d'autres que si le dépôt est public.

`.github/workflows/build.yml` vérifie à chaque `git push` (hors tags) que tout compile et que les
tests passent, sans ASIO.

## Traduire l'interface

Le code est écrit en français ; chaque texte visible passe par `ui::text ("…")` (interface) ou
`rc::tr ("…")` (moteur, modèle), qui le traduisent avec la table de la langue choisie
(`Source/App/Translation.h`). La table anglaise est `Resources/Translations/en.txt`, intégrée à
l'exécutable :

```
"Ajouter un plugin" = "Add a plugin"
```

Une ligne par texte, la clé recopiée **exactement** (espaces compris) ; `\n` pour un retour à la
ligne, `\"` pour un guillemet. Un texte absent de la table reste en français. Tout nouveau texte
visible doit y être ajouté. Les fragments assemblés (`ui::text ("Supprimer ") + nom`) se traduisent
séparément. Pour une autre langue : une table `xx.txt` de plus, et son choix dans `Translation.cpp`
et les Préférences.

## Licence

Raclette est un logiciel libre, sous licence **GNU AGPL v3** (fichier `LICENSE`) : chacun peut
l'utiliser, le copier, le modifier et le partager, à condition de partager aussi ses modifications
sous la même licence. Composants utilisés :
- **JUCE** (https://juce.com), sous licence AGPLv3 ;
- police **Inter** (https://rsms.me/inter/), sous licence SIL Open Font License 1.1
  (`Resources/Fonts/LICENSE-Inter.txt`) ;
- icônes **Lucide** (https://lucide.dev), sous licence ISC (`Resources/Icons/LICENSE-Lucide.txt`) ;
- **SDK ASIO** de Steinberg, sous licence GPLv3 (option ouverte de sa double licence).
  ASIO est une technologie et une marque de Steinberg Media Technologies GmbH.

## Personnaliser : nom, éditeur, icône

Tout se règle en haut de `CMakeLists.txt` :
```cmake
set(APP_NAME    "Raclette")                     # nom affiché, nom du .exe / .app, dossier de données
set(APP_COMPANY "Brutal")
set(APP_BUNDLE  "com.brutal.raclette")         # identifiant unique, sans espace ni accent
set(APP_ICON    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icon.png")
```
- Icône : une image PNG carrée (1024 × 1024 conseillé) placée dans `Resources/Icon.png`. JUCE en
  tire l'icône Windows (.ico) et macOS (.icns).
- Après une modification : relancer la configuration (`cmake --preset ...`), puis recompiler.
- Changer `APP_NAME` change aussi le dossier de données (réglages, liste des plugins, blueprints) :
  copier l'ancien dossier `%APPDATA%\<ancien nom>` (ou `~/Library/Application Support/<ancien nom>`)
  sous le nouveau nom pour garder ses réglages.

## Ce que fait l'application

- **Show** :
  - **bibliothèque** de chansons du projet, indépendante des setlists ;
  - **plusieurs setlists** (nouvelle, renommer, dupliquer, supprimer), une seule active ;
    une chanson peut figurer dans plusieurs setlists ;
  - **durées** : durée de chaque chanson, heure de passage depuis le début du set,
    durée totale (une chanson en boucle compte pour un passage) ;
  - chaque ligne de la setlist montre aussi le snapshot de début (icône appareil photo), le tempo
    et l'action de fin (carré : stop, flèche : suivante, flèches circulaires : boucle) ; sur une
    liste étroite, snapshot puis tempo s'effacent pour laisser la place au titre ;
  - chansons (tempo, signature, longueur, action de fin : stop / suivante / boucle),
    parties avec tempo et signature propres, tempo progressif (accelerando / ritardando) ;
  - **boucles** : une chanson (action de fin « Boucle ») ou une partie (« Boucler la partie »,
    de son début à la partie suivante) boucle sans fin, à l'échantillon près. Chaque boucle a sa
    **sortie** (« Sortie de la boucle » pour la chanson, liste sous « Boucler la partie ») :
    - *Sortie immédiate* : partie / chanson suivante et arrêt agissent tout de suite ;
    - *Terminer la boucle avant d'en sortir* (pendant la lecture) :
      - partie en boucle : « Partie suivante » sort à la fin du tour en cours, « Arrêt » arrête
        à la fin du tour ; « Chanson suivante » ignore la boucle et part tout de suite ;
      - chanson en boucle : « Chanson suivante » enchaîne à la fin du tour, « Arrêt » arrête
        à la fin du tour ;
      - deux appuis sur la même commande en moins de 2 s, **de la même source** (clavier,
        MIDI via une macro, ou boutons de l'interface), agissent tout de suite ;
      - « Partie suivante » sur la dernière partie suit les règles de « Chanson suivante » ;
      - « Chanson / partie précédente », un saut, « Aller à » et la panique ignorent les boucles
        (et annulent une sortie en attente).
    Une partie en boucle laisse passer la lecture quand la sortie de la chanson est en attente.
    La barre de transport et le mode Live affichent la boucle en cours et, en orange, la sortie
    en attente. Si chanson et partie bouclent, la partie (la plus intérieure) décide ;
  - une chanson hors setlist peut être éditée et écoutée (double-clic sur une de ses parties).
- **Timeline** : la chanson sélectionnée dans l'onglet Show (elle suit aussi le transport quand
  il change de chanson). **Chaque chanson a ses propres pistes** (le solo ne vaut que dans sa
  chanson) ; les projets d'avant, aux pistes communes, sont convertis à l'ouverture : une piste
  utilisée par plusieurs chansons est dupliquée pour chacune, avec sa node et ses câbles ; pistes audio, événements audio (glisser-déposer, déplacement, découpe,
  fondus, gain, normalisation), parties, tête de lecture.
  - Ligne **Contrôles** sous la règle : changements de tempo (progressifs ou non), de signature
    et appels de snapshot posés librement, sans créer de partie. Double-clic sur la ligne pour
    en créer un (valeurs par défaut = celles en vigueur à cet endroit) ; glisser pour déplacer
    (magnétisme ; une signature reste en début de mesure) ; double-clic sur un marqueur pour le
    modifier ; clic droit ou Suppr pour le supprimer. À position égale, ces événements
    l'emportent sur ceux de la partie.
  - **Pistes MIDI** (« + Piste » → Piste MIDI) : une node du rack avec une sortie MIDI, câblée par
    défaut vers « Toutes les sorties » du node Sorties MIDI (à recâbler vers une sortie précise ou un
    instrument VST si besoin).
    Canal de sortie au choix dans l'en-tête de piste ; mute, solo, MIDI learn, snapshots.
  - **Clips MIDI** : double-clic sur une piste MIDI pour créer un clip d'une mesure, glisser pour
    déplacer, bord droit pour la longueur, clic droit pour renommer / dupliquer / supprimer.
    Les fichiers .mid déposés deviennent des clips (pistes et canaux fusionnés, tempo du fichier
    ignoré : le clip suit le tempo de la chanson).
  - **Éditeur MIDI** (double-clic sur un clip) : piano roll avec grille (1/4 à 1/32, triolets,
    libre), ajout / suppression au double-clic, déplacement et durée à la souris, lasso,
    transposition aux flèches, quantification (Q), duplication (Ctrl+D) ; ligne des vélocités
    (peinture à la souris) ; ligne des contrôleurs : sustain, Program Change et tous les CC
    (un point dans la liste signale un contrôleur utilisé). Les notes sont jouées à l'écoute
    pendant l'édition.
  - **Automation** (« + Automation ») : une ligne par paramètre, sous les pistes, propre à chaque
    chanson. N'importe quel paramètre du rack : plugins (avec « Dernier touché » en tête de liste),
    modules, volume / mute des pistes, clic, bypass. Double-clic pour ajouter un point, glisser
    pour le déplacer (magnétisme, Alt pour s'en passer), double-clic sur un point pour saisir sa
    valeur au clavier (dans l'unité du paramètre : `-6 dB`, `1.2 kHz`, `On`…), clic droit pour le
    supprimer. Interpolation linéaire, valeur tenue avant le premier et après le dernier point.
    L'en-tête montre la valeur en cours et permet de désactiver la ligne.
    En lecture, l'automation l'emporte sur les snapshots ; mais elle n'écrit le paramètre que
    quand la courbe bouge : sur une portion plate, il reste réglable à la main ou en MIDI.
  - **Ligne « Appels de snapshot »** (« + Automation », en tête du menu) : une ligne dédiée aux
    appels de snapshot de la chanson. Double-clic ou clic droit pour en poser un (au magnétisme),
    glisser pour le déplacer, double-clic sur un appel pour le modifier, clic droit ou Suppr pour
    le supprimer. Chaque bande colorée montre le snapshot en vigueur jusqu'à l'appel suivant ;
    l'en-tête affiche le snapshot en cours. Décocher « Active » coupe tous les appels de snapshot
    posés dans la chanson (ceux des parties restent). Ce sont les mêmes appels que ceux de la piste
    de contrôle : tant que la ligne existe, ils ne sont montrés que sur elle ; si on la supprime,
    ils y reviennent.
  - En lecture, un saut, une boucle ou l'arrêt relâchent les notes en cours (pas de note
    bloquée) ; après un saut, les derniers CC et Program Change sont renvoyés (« chase »).
- **Console** : une tranche par entrée et par sortie activée de l'interface audio (les 32 premiers
  canaux physiques de chaque sens). Entrées : gain, mute, solo ; sorties : volume, mute ;
  vumètres crête. Les noms sont ceux des broches du rack. Clic droit sur une tranche : MIDI learn,
  rappel par les snapshots, retour à 0 dB. Automatisable dans la timeline (« + Automation » >
  Console). Les gains s'appliquent directement au flux du pilote, avant et après le rack.
- **Enregistrement** :
  - **pistes de la timeline** : « R » arme une piste, « Rec » (barre de transport) active le
    mode enregistrement ; pendant la lecture, les pistes armées de la chanson en cours
    enregistrent. Une piste audio enregistre ce qui arrive sur ses broches d'entrée dans le
    rack (câblez-y les entrées de l'interface) : mono, ou stéréo si la 2e broche est câblée.
    « I » écoute l'entrée. Une piste MIDI enregistre ce qui arrive sur son entrée MIDI, et le
    renvoie (thru) sur son canal tant qu'elle est armée.
  - une prise s'arrête à l'arrêt du transport ou au premier saut (boucle, chanson suivante,
    déplacement) ; la suivante démarre aussitôt. Audio : fichier WAV 24 bits, posé en
    remplacement de ce qui était dessous sur la piste, latence de l'interface compensée.
    MIDI : un clip de mesures entières. Une prise = une étape d'annulation.
  - **enregistreur multipiste** (module « Enregistreur » du rack) : un fichier par entrée
    (mono ou stéréo, jusqu'à 32), tant que son paramètre « Enregistrement » est actif, quel que
    soit le transport. Laissé actif dans le projet, il enregistre dès l'ouverture. Le
    paramètre est assignable en MIDI, rappelable par snapshot, automatisable.
    Sa fenêtre montre la session sur une timeline (une ligne par piste) et la relit, pour les
    séances de travail : « ▶ Relire » ou Espace (le projet ne démarre pas), un potard de volume
    par piste, sortie mono du module, clic dans la timeline pour se placer. La relecture
    n'est possible ni pendant la lecture du projet (qui l'arrête), ni pendant
    l'enregistrement. Les enregistrements successifs allongent les fichiers de la session ;
    « Fermer l'enregistrement » vide la timeline et le suivant crée de nouveaux fichiers. La
    liste « Dossier » recharge un ancien enregistrement pour le relire ; le champ « Nom » nomme
    le dossier (à la création de la session, ou au renommage à la fermeture), avec _002, _003…
    en cas de doublon.
    **Entrées MIDI** (clic droit > Configurer… > « Entrées MIDI », 0 à 16) : chaque entrée MIDI
    devient une piste de la session (une ligne orange dans la timeline, un trait par note) et un
    fichier `.mid` dans le dossier de la session (« 09 MIDI 1.mid »…, à la suite des WAV). Le module
    a autant de sorties MIDI que d'entrées : pendant la relecture, la piste MIDI n rejoue sur la
    sortie MIDI n (câblez-la vers un instrument pour réentendre la prise). Les entrées / sorties
    MIDI en plus apparaissent sous la première (« MIDI 1 », « MIDI 2 »…). Un enregistreur peut
    n'avoir aucune entrée audio (seulement du MIDI). Un dossier rechargé relit aussi ses `.mid`.
  - fichiers dans « <projet> - Enregistrements » à côté du projet (sinon
    Documents/<nom>/Enregistrements) ; un dossier « <nom> <date> » par session multipiste.
- **Panique** (bouton de la barre de transport, Échap, menu Édition) : arrêt, et coupure de tout
  sur les 16 canaux (notes, son, sustain) dans les plugins, les pistes MIDI et toutes les sorties MIDI
  de l'interface ; les tampons internes des plugins (queues de reverb, delay) sont vidés.
- **Raccourcis** (onglet Raccourcis) : lecture / arrêt, arrêt, début de la chanson, chanson et
  partie précédente / suivante, clic, mode enregistrement, panique, mode Live, layout Live
  suivant — réaffectables,
  mémorisés, et actifs partout : tous les onglets, l'éditeur MIDI, les fenêtres des plugins et
  des paramètres, le mode Live (seul un champ de saisie garde ses touches). Par défaut :
  Espace, Début, Page préc. / suiv., Ctrl + ← / →, K, Ctrl + R, Échap, F11, Maj + F11.
  Dans une boucle à terminer, appuyer deux fois (moins de 2 s) sur Espace, Page suiv. ou
  Ctrl + → sort tout de suite (voir **boucles**).
- **Mode Live** (bouton « Live », F11, menu Affichage) : plein écran pour la scène. Chanson en
  cours en grand, partie, position, tempo, pulsations de la mesure, partie suivante et mesures
  restantes, chanson suivante de la setlist, timeline des parties qui défile sous une tête de
  lecture fixe au centre.
- **Layouts Live** (Affichage › Layouts Live…) : la vue Live se compose de widgets placés
  librement : chacun des éléments ci-dessus, le bouton « Quitter », et aussi :
  - **Horloge** (heure du système, secondes au choix).
  - **Décompte** (festivals, créneau imposé) : temps restant en grand, boutons Démarrer / Pause
    et Réinitialiser (masquables). Dans la vue Live, un clic sur le temps permet de saisir la
    durée : « 45 » (minutes), « 12:30 », « 1:15:00 », puis Entrée. Orange puis rouge sous des
    seuils réglables (5 et 1 min par défaut) ; après zéro, compte le dépassement (+mm:ss) ou
    reste à zéro. Un seul décompte pour toute l'application (tous les widgets Décompte le
    partagent), durée mémorisée ; raccourcis « Décompte : démarrer / pause » et
    « Décompte : réinitialiser » (sans touche par défaut, à affecter dans l'onglet Raccourcis).
  - **Setlist complète** : numéros et durées (au choix), chanson en cours mise en évidence
    (couleur réglable), chansons jouées estompées (couleur réglable) ; la liste défile pour
    garder la chanson en cours visible (nombre de lignes réglable). Repérage de la chanson en
    cours, à combiner : fond coloré, flèche à gauche, barre de progression en fond (avancement
    dans la chanson, couleur réglable).
  - **Vumètres** : entrées et / ou sorties de l'interface activées dans l'onglet Audio / MIDI
    (crête, -60 à +6 dB, repère à 0 dB), tous les canaux ou une liste (« 1-2, 5 »), verticaux
    ou horizontaux, avec le nom des canaux (celui de leur broche dans le rack).
  - **Paramètre** : l'état d'un paramètre d'un node du rack (bypass, paramètre d'un plugin ou
    d'un module, arrêt forcé), en potard, fader, LED (allumée à partir de la moitié de la
    course) ou valeur seule ; nom (automatique « node · paramètre » ou personnalisé) et valeur
    affichables, couleur de l'indicateur. Affichage seul : rien ne se règle depuis la vue Live.
    Le node est désigné par son nom, puisque les layouts sont communs à tous les shows : un
    même nom de node d'un show à l'autre (« Ampli guitare »…) garde le widget fonctionnel ; un
    node absent du show ouvert s'affiche grisé.
  - **Texte** : texte libre sur plusieurs lignes, mis en forme par balises et rempli par des
    variables. « Modifier le texte… » (inspecteur) ouvre une fenêtre avec une barre de mise en
    forme (autour de la sélection), l'aperçu avec les vraies données et la liste de toutes les
    variables (double-clic : insérer). Réglages : taille et police de base, alignement
    horizontal et vertical, gras, italique, couleur.
    - Balises : `<b>gras</b>`, `<i>italique</i>`, `<u>souligné</u>`,
      `<color=#ff8800>couleur</color>` (ou un nom : `red`, `white`…), `<size=64>taille</size>`,
      `<font=Arial>police</font>`. Les tailles sont en points pour un écran de 1080 pixels de
      haut, et suivent la taille réelle de l'écran. Une balise inconnue reste du texte.
    - Variables : `{{song.title}}`, `{{song.number}}`, `{{song.duration}}`,
      `{{song.remaining}}`, `{{part.name}}`, `{{part.next}}`, `{{part.barsToNext}}`,
      `{{position.bar}}`, `{{position.beat}}`, `{{tempo}}`, `{{signature}}`,
      `{{transport.state}}`, `{{loop.status}}`, `{{setlist.name}}`, `{{setlist.position}}`,
      `{{setlist.count}}`, `{{setlist.duration}}`, `{{nextSong.title}}`, `{{show.name}}`,
      `{{time}}`, `{{time.seconds}}`, `{{date}}`, `{{countdown}}`, et la valeur d'un paramètre :
      `{{node:Nom du node.Nom du paramètre}}` (ex. `{{node:Ampli guitare.Gain}}`, ou
      `.Bypass`, `.Arrêt forcé`). Une variable inconnue reste affichée telle quelle.
  - Éditeur dédié : aperçu au format de l'écran (16:9, 16:10, 4:3, 21:9 ou un écran branché),
    avec de vraies données. Glisser un widget pour le déplacer, ses poignées pour le
    redimensionner, aimantés à la grille (Alt : sans aimant ; Grille / Magnétisme dans la barre).
    « + Ajouter », liste des widgets (case : visible), dupliquer, supprimer, vers l'avant /
    l'arrière, clic droit sur un widget. Clavier : flèches (une case, Maj : cinq), Suppr,
    Ctrl + D, Ctrl + Z / Ctrl + Y, Échap (désélectionner).
  - Réglages du widget (à droite) : position et taille en % de l'écran, visible, couleur
    (« Automatique » : celle d'origine) ; pour les textes : taille (% de la hauteur du widget),
    alignement, gras, italique.
    - **Cadre** (tous les widgets) : fond, bordure et son épaisseur, arrondi des angles, marge
      intérieure (en points pour un écran de 1080 pixels de haut). Couleurs avec transparence.
    - **Couleurs** des éléments, selon le widget : lecture / arrêt, première pulsation, tête de
      lecture et fond de la timeline, sortie de boucle en attente, seuils du décompte, niveaux
      et fond des vumètres, rail du potard et du fader.
    - Sans sélection (clic dans le vide de l'aperçu, ou Échap) : **fond de l'écran** et grille
      du layout.
  - Layouts communs à toute l'application (pas au show) : nouveau, dupliquer, renommer,
    supprimer (corbeille), importer / exporter un fichier `.rclayout`. Enregistrement
    automatique ; la vue Live suit les modifications en direct.
  - « Par défaut » (la vue d'origine) ne se modifie pas : le dupliquer pour le personnaliser.
  - Layout utilisé : « Utiliser en live » dans l'éditeur, menu Affichage, ou Maj + F11 (layout
    suivant, réaffectable).
- **LFO** (onglet LFO) : sinus, carré, triangle ; fréquence en temps (calée sur la position
  dans la chanson, libre à l'arrêt) ou en Hz ; amplitude, offset, phase. Chaque LFO pilote un
  ou plusieurs paramètres du rack, chacun dans sa plage (min / max).
- **Module Macro** : déclenché par une touche, un message MIDI arrivant sur son entrée (note,
  CC en appui, Program Change) et / ou son paramètre « Déclencher » (MIDI learn, automation).
  Actions dans l'ordre : transport, aller à une partie / une entrée de setlist, rappeler un
  snapshot, envoyer du MIDI (sur la sortie du module), bypass d'un plugin, clic, panique,
  régler un paramètre. « Déclencher maintenant » pour tester. Une touche de macro passe avant
  le raccourci de même touche.
- **Module Sequencer** (modules MIDI) : grille façon boîte à rythmes, jusqu'à 16 lignes (une note chacune) et
  32 pas, résolution 1/4 à 1/32 (triolets compris), durée des notes, canal, vélocité par case.
- **Module Euclidean generator** (modules MIDI) : jusqu'à 16 cercles indépendants ; chacun découpe une mesure de 4 temps
  en n pas (signature ignorée), y répartit k coups au mieux, avec rotation, note, vélocité,
  canal. Sortie « Tous » et une sortie MIDI par cercle dans le rack. Nombre de cercles :
  « Configurer… ».
  Les deux séquenceurs suivent le transport (calés sur la chanson) et se taisent à l'arrêt.
  « Écouter » (dans leur fenêtre) joue la séquence sans lancer la lecture : tempo de la chanson
  en cours, depuis son début ; s'arrête quand la lecture démarre ou à la fermeture de la fenêtre.
- **Module Volume to CC** (modules MIDI) : entrée audio (mono), sortie MIDI. Le niveau (crête lissée, en dB
  entre « Plancher » et 0 dB, après le gain d'entrée) devient un CC entre « Sortie min » et
  « Sortie max » (min > max : sens inversé). « Envois / s » limite la cadence (ToneX…),
  « Lissage » (ms) calme les variations, « Seuil de variation » (%) ignore les petites
  oscillations autour du dernier envoi. Vumètre et dernière valeur envoyée dans la fenêtre.
- **Module Velocity to CC** (modules MIDI) : chaque note jouée devient un CC qui vaut sa vélocité (numéro au
  choix, canal de la note ou canal fixe) ; les note-off disparaissent, le reste passe.
- **Module Comp** (modules MIDI) : la vélocité des notes passe par une courbe (logarithmique à
  exponentielle), entre un plancher et un plafond ; courbe affichée avec la dernière note.
- **Module Sample launcher** (modules audio) : une touche de pad façon MPC.
  - Une note MIDI (réglable, ou « Apprendre » : la prochaine note reçue), sur un canal ou tous,
    déclenche les samples de la touche (WAV, MP3, AIFF, FLAC…), décodés en mémoire. Sortie stéréo.
  - Plusieurs samples par touche, chacun avec sa **plage de vélocité** (et son gain) : une note joue
    tous ceux dont la plage contient sa vélocité (couches superposées, ou une couche par nuance).
    Une carte des vélocités montre les plages et la dernière vélocité jouée.
  - **Édition d'un sample** (bouton crayon) : sa forme d'onde, sur un axe qui part de la note.
    Glisser le son le **décale** (ou champ « Décalage », en ms) : à droite, il part plus tard ; à
    gauche, son début est sauté. **Enveloppe** de volume (0 à 100 %) : double-clic pour ajouter un
    point, glisser pour le déplacer, double-clic sur un point pour saisir sa position et sa valeur,
    clic droit pour le supprimer. Molette : défiler ; Ctrl/Cmd + molette : zoom. Le fichier n'est
    jamais modifié ; tout est annulable. Une modification coupe les sons en cours de la touche.
  - Réglages (paramètres : MIDI learn, snapshots, automation) : note, canal, volume, volume selon
    la vélocité, note-off qui arrête le son (sinon le sample joue jusqu'au bout), une seule voix.
  - **Glisser-déposer** : des fichiers lâchés sur la touche (dans le rack ou dans la fenêtre du
    module) s'y ajoutent ; lâchés sur le fond du rack, ils créent un nouveau Sample launcher.
    Chaque fichier est **copié dans le dossier des samples** (« <show> - Samples » à côté du show,
    réglable dans les Préférences). Même nom déjà présent : contenu identique (somme de contrôle
    MD5) -> le fichier existant est réutilisé, sans doublon ; contenu différent -> copie
    « nom_002 », « nom_003 »…
  - **Dessin** : la node est une touche de pad (caoutchouc, face rétroéclairée qui s'allume à chaque
    coup selon la vélocité). Sa couleur se change comme celle de toute node (orange par défaut) ;
    son texte affiche la note (« C1 · 36 ») ou le texte choisi dans la fenêtre du module.
    Clic sur la touche (fenêtre du module) : écoute, plus fort en haut.
- **Clic** : sons par défaut ou fichiers WAV (temps fort / autres pulsations), sortie MIDI
  (canal, notes, vélocités), réglages via le bouton « … » à côté de « Clic ».
- **Rack** : le graphe de nodes du projet. Il suit la chanson en cours : les pistes des autres
  chansons et les plugins éteints dans celle-ci sont masqués avec leurs câbles (« Tout afficher »
  pour les voir tous). Les pistes de chaque chanson occupent la même zone du rack.
  - **Mode performance** (case dans la barre du rack, mémorisée) : coupe les animations du rack
    (câbles, pads), qui ne coûtent alors plus rien. Même sans lui, seuls les câbles qui bougent
    sont redessinés.
  - Nodes : entrées / sorties audio et MIDI de l'interface (seuls les canaux activés dans
    l'onglet Audio / MIDI apparaissent), une node par piste de la timeline, le clic, les plugins.
  - **Entrées MIDI / Sorties MIDI** : une broche par appareil MIDI, à son nom, plus une broche
    commune en tête : « Tous les ports » (toutes les entrées réunies) et « Toutes les sorties »
    (envoi à toutes les sorties cochées). Chaque show retient les appareils qu'il a vus, dans
    l'ordre : un appareil débranché ou décoché garde sa place, sa broche est masquée et ses câbles
    reviennent avec lui.
  - **Modules hardware** (clic droit > « Ajouter un module hardware » : Entrée audio, Sortie audio,
    Entrée MIDI, Sortie MIDI) : des tuyaux vers / depuis l'interface et les appareils MIDI, à poser
    n'importe où dans le rack (près de la chaîne qu'ils alimentent, par exemple). « Ports… » (ou
    double-clic) choisit les ports montrés, une broche chacun, dans l'ordre voulu ; **doublons
    permis** (une même entrée peut alimenter deux chaînes, une même sortie recevoir plusieurs nodes,
    additionnées). MIDI : à partir de deux ports, une broche commune « Tous » plus une par port. Un
    port désactivé ou débranché garde sa broche, muette, et ses câbles. Coût quasi nul : l'audio
    passe tel quel, sans traitement (liens cachés vers les nodes fixes Entrées / Sorties audio), le MIDI lit
    les tampons par appareil déjà remplis. Pas d'éditeur ni d'arrêt forcé pour ces modules.
  - Câbler : glisser d'une broche à l'autre (rond = audio, carré = MIDI). Clic droit sur un câble,
    ou sélection + Suppr, pour le supprimer.
  - Plugins : clic droit sur le fond ou « + Plugin » ; double-clic pour l'éditeur ; clic droit pour
    bypass, activité, renommer, supprimer. Leurs réglages sont enregistrés dans le projet.
  - **Fenêtres des nodes** (éditeurs de plugins et de modules, « Paramètres et MIDI learn ») :
    toujours au-dessus de la fenêtre principale (jamais cachées derrière), sans passer devant les
    autres logiciels. Leur ordre ne change plus tout seul (clic dedans, plugin, système) : seules
    l'ouverture et le double-clic sur la node dans le rack la mettent au premier plan (Windows).
  - **Couleur** : clic droit sur une node (ou une sélection) > « Couleur… » ; « Couleur par défaut »
    revient à celle du type (plugins violets, modules verts, **modules MIDI rouges**…). Annulable.
  - **Arrêt forcé** (clic droit sur un plugin ou un module, ou sur une sélection) : un bypass avec
    déchargement complet de la mémoire, pour les solutions de secours (un préampli de rechange prêt
    dans le rack, sans aucun coût tant qu'il ne sert pas). La node est remplacée par un passe-plat
    aux mêmes broches (signal direct ; un instrument se tait), dessiné grisé avec un cadre pointillé
    rouge et marqué [arrêt forcé]. Ce n'est **pas un paramètre** : ni MIDI learn, ni macro, ni
    snapshot, ni automation, ni LFO, absent de « Paramètres et MIDI learn » ; Ctrl+Z ne l'annule
    pas. Seul « Réactiver… » dans le menu de la node la recharge (confirmation demandée dans les
    deux sens), avec ses réglages, ses assignations MIDI et ses câbles. Enregistré avec le projet.
  - Trois états par plugin :
    - **actif** : traitement normal ;
    - **bypass** : le plugin tourne en mode bypass, ce qui conserve les queues de reverb / delay ;
    - **éteint** : le plugin n'est plus appelé, zéro CPU (effet : signal direct ; synthé : silence).
  - **Activité par chanson** (clic droit > Activité…) : « toujours actif », ou seulement dans
    les chansons cochées. Ailleurs, le plugin est éteint ; il se rallume instantanément, au bloc
    audio près, y compris en plein enchaînement. Un « all notes off » est envoyé à chaque
    transition. Le plugin reste chargé en mémoire (pour le décharger : « Arrêt forcé »).
  - Clic droit sur une broche d'entrée / sortie de l'interface : la renommer. Le nom est attaché
    au canal physique, et le suit même si d'autres canaux sont activés.
  - Une nouvelle piste est câblée par défaut vers les sorties 1-2. Un plugin introuvable reste
    dans le rack (en rouge) avec ses câbles, pour ne rien perdre en ouvrant le projet ailleurs.
  - **Navigation** : molette = zoom centré sur la souris (pincement sur un trackpad), clic molette
    maintenu = déplacer la vue, « Cadrer » = montrer toutes les nodes. Le zoom est affiché en bas
    à gauche ; un projet ouvert est cadré automatiquement.
  - **Sélection multiple** : glisser sur le fond (rectangle), Maj ou Ctrl-clic pour ajouter /
    retirer une node, Ctrl+A pour tout, Échap pour rien. Le groupe se déplace d'un bloc (une seule
    étape d'annulation), se duplique (Ctrl+D, réglages compris) et se supprime avec Suppr ou le
    clic droit. Les pistes et entrées / sorties ne sont jamais supprimées ni copiées.
  - **Câbles animés** : un câble qui transporte du signal s'illumine et des impulsions y circulent
    vers l'entrée. Audio : brillance proportionnelle au niveau crête de la sortie (de -60 à 0 dB) ;
    MIDI : un éclair à chaque message. Les câbles au repos sont légèrement atténués.
- **Blueprints** : des groupes de nodes réutilisables d'un projet à l'autre.
  - Créer : sélectionner des nodes, clic droit › « Enregistrer comme blueprint… ». Sont gardés :
    les plugins et modules, leurs réglages (état complet), leur configuration, les noms de broches,
    leur disposition et les câbles qui les relient entre eux (pas ceux vers le reste du rack).
    L'activité par chanson est remise à « toujours actif » (les chansons sont propres au projet).
  - Insérer : clic droit sur le fond (ou « + Plugin ») › section « Blueprints » : le groupe arrive
    à l'emplacement du clic, sélectionné, prêt à être déplacé et câblé. Annulable d'un coup.
  - Gérer : onglet **Blueprints** (renommer, supprimer vers la corbeille, ouvrir le dossier).
  - Rangés hors des projets, un fichier `.rcblueprint` par modèle (les anciens `.lsblueprint` sont toujours lus), dans
    `%APPDATA%\<nom>\Blueprints` (Windows) ou `~/Library/Application Support/<nom>/Blueprints`
    (macOS) : on peut les copier sur une autre machine (« Actualiser » relit le dossier).
- **Paramètres et MIDI learn** :
  - tout réglage du rack est un paramètre : ceux des plugins, le bypass de chaque plugin,
    le volume et le mute de chaque piste, la mise en marche et le volume du clic ;
  - clic droit sur une node > « Paramètres et MIDI learn… » : liste filtrable, curseurs,
    assignations, bouton « Learn… » par paramètre ;
  - pour un plugin : « MIDI learn : dernier paramètre touché » (on tourne un bouton dans son
    interface, puis on assigne) ; clic droit sur une piste de la timeline : learn du volume / mute ;
  - la boîte de learn écoute le prochain contrôleur, puis tout reste réglable à la main :
    port (ou tous), canal (ou tous), numéro de CC, mode absolu ou bascule, plage min / max ;
  - les CC sont appliqués dès leur arrivée, sur le thread MIDI (aucune latence ajoutée) ;
    les mouvements MIDI ne remplissent pas l'historique d'annulation, les assignations si.
- **Snapshots** (panneau à droite de l'onglet Rack), façon scènes du Quad Cortex :
  - « Capturer » mémorise la valeur de tous les paramètres du rack ; « Mettre à jour » recapture ;
  - rappel : double-clic / « Rappeler », Program Change (PC 0 = 1er snapshot, canal et port au choix),
    début de chanson (« Snapshot au début » dans l'éditeur de chanson), début de partie
    (dans l'éditeur de partie, ◆ dans la timeline) ;
  - le rappel est appliqué par le moteur audio au bloc près, y compris en plein enchaînement ;
    après un saut (double-clic sur une partie, chanson suivante…), le snapshot en vigueur à la
    nouvelle position est appliqué ;
  - opt-in : seuls les paramètres cochés « Snap. » (décochés par défaut) sont rappelés ; « Tout
    inclure / Tout exclure » agit sur la liste affichée (recherche comprise) ; une node entière
    peut aussi être écartée. Toutes les valeurs sont capturées : cocher un paramètre plus tard ne
    demande pas de recapturer ;
  - un snapshot mémorise les paramètres exposés par les plugins, pas leur état interne non exposé.
- **Modules** (clic droit dans le rack) : « Ajouter un module hardware » (voir plus haut) et deux catégories, « Ajouter un module » (Level, Mixer,
  Router, Enregistreur, Sample launcher, Macro) et « Ajouter un module MIDI » (Filter, Sequencer,
  Euclidean generator, Velocity to CC, Volume to CC, Comp ; rouges par défaut). Les modules MIDI
  d'un ancien projet qui portaient encore leur ancien nom par défaut (MIDI Filter, Séquenceur,
  Euclidien, Vélocité vers CC, Volume vers CC, MIDI comp) prennent le nouveau à l'ouverture.
  Modules utilitaires :
  - **Level** : volume, mute ;
  - **Mixer** : console de retours, N entrées -> M sorties (les mix). Chaque entrée a un mute et
    un départ vers chaque mix ; chaque mix a son volume général et son mute. Éditeur en grille
    (une ligne par entrée, une colonne par mix, masters en bas). Par défaut : 4 entrées, 2 mix,
    départs à 0 dB ;
  - **Router** : une entrée -> N sorties, un interrupteur par sortie (fondu de 10 ms, sans clic) ;
  - **Filter** (module MIDI) : canal, notes / CC / PC avec plages, pitch bend, aftertouch, autres messages ;
  - entrées / sorties mono par défaut (stéréo au choix), nombre réglable (clic droit >
    Configurer…, qui ne montre que les réglages utiles au module) ; clic droit sur une broche pour
    nommer une entrée / sortie ; double-clic
    pour l'éditeur ; tous les réglages sont des paramètres (MIDI learn, snapshots) et sont
    enregistrés dans le projet.
- **Audio / MIDI** : pilote, canaux, buffer, entrées MIDI ; **plusieurs sorties MIDI** à cocher (chacune
  a sa broche sur le node Sorties MIDI du rack). Les notes du clic vont où son câble MIDI les mène
  (par défaut : toutes les sorties).
- **Plugins** : scan VST3 (+ AU sur macOS), mémorisé.
- **Langue** : français ou anglais. Par défaut (« Automatique »), celle du système : français si
  Windows / macOS est en français, anglais sinon. Se change dans Fichier › Préférences › Langue,
  pris en compte au redémarrage.
- **Apparence** : thème sombre aux gris neutres, police Inter intégrée (même rendu sous Windows et
  macOS). La **couleur d'accent** (sélections, valeurs, onglet actif) se choisit dans Fichier ›
  Préférences › Apparence : couleurs toutes prêtes ou sélecteur libre, appliquée tout de suite.
  Icônes vectorielles (Lucide) dans les barres d'outils.
  Fenêtres des modules (Mixer, Recorder, séquenceurs, outils MIDI, Macro, Sample launcher) en style
  « plugin » : potards en relief avec arc lumineux, faders à capuchon, boutons allumés qui rayonnent.
- **Préférences** (Fichier › Préférences…) : où sont rangés les fichiers, la langue, le démarrage et
  l'apparence.

  | Fichiers | Par défaut | Réglable |
  |---|---|---|
  | Shows (`.rcshow` ; les anciens `.lsshow` s'ouvrent toujours) | là où on les enregistre ; dossier proposé : `Documents/<nom>` | oui (dossier proposé) |
  | Enregistrements (pistes, enregistreur multipiste) | `<show> - Enregistrements`, à côté du show ; show pas encore enregistré : `Documents/<nom>/Enregistrements` | oui : à côté du show ou dossier fixe |
  | Blueprints | `<données>/Blueprints` | oui (copie proposée des existants) |
  | Layouts Live (`.rclayout`) | `<données>/Layouts` | oui |
  | Samples (Sample launcher) | `<show> - Samples`, à côté du show ; show pas encore enregistré : `Documents/<nom>/Samples` | oui : à côté du show ou dossier fixe |
  | Audio de la timeline (copié à l'import) et médias rassemblés | `<show> - Médias`, à côté du show ; show pas encore enregistré : copié au premier enregistrement | non |
  | Réglages, plugins scannés, raccourcis | `<données>` = `%APPDATA%\<nom>` (Windows), `~/Library/Application Support/<nom>` (macOS) | non |

  `<nom>` est le nom de l'application (APP_NAME). Un dossier choisi sur un disque absent est
  ignoré (retour à l'emplacement par défaut). « Rouvrir le dernier show au démarrage » se règle aussi ici.
- Fichier `.rcshow` (anciens `.lsshow` lus), annuler / rétablir, réouverture du dernier show.

### Raccourcis

| Touche | Action |
|---|---|
| Espace | Lecture / stop |
| Page suivante / précédente | Chanson suivante / précédente |
| Ctrl (Cmd) + → / ← | Partie suivante / précédente |
| Ctrl (Cmd) + S, Maj + S, O, N | Enregistrer, enregistrer sous, ouvrir, nouveau |
| Ctrl (Cmd) + Z, Maj + Z ou Y | Annuler, rétablir |
| Suppr (timeline) | Supprimer l'événement sélectionné |
| Suppr (rack) | Supprimer le câble ou les nodes sélectionnés |
| Ctrl (Cmd) + A / D (rack) | Tout sélectionner / dupliquer la sélection |
| Molette, clic molette (rack) | Zoom autour de la souris, déplacer la vue |

## Conventions musicales

- Le **tempo est en noires par minute**, comme dans les DAW. Une mesure de 7/8 dure 3,5 noires :
  passer de 4/4 à 7/8 au même tempo garde la croche à la même vitesse.
- La **pulsation** est l'unité du dénominateur (la croche en 7/8). Le clic marque chaque pulsation,
  avec un accent en début de mesure, et le compteur affiche « mesure.pulsation ».
- Un **tempo progressif** évolue linéairement (en temps musical) jusqu'au changement de tempo
  suivant. Le calcul est exact (formule fermée), sans approximation ni dérive.

## Architecture

```
Source/
  App/              Réglages, dossiers, langue de l'interface (Translation).
  Model/            Le show (ValueTree) : source de vérité, annulable. Calculs musicaux purs.
  Engine/
    TransportLogic  Transport pur et testé : découpe chaque bloc aux frontières de chanson et de
                    partie en boucle ; exécute les sorties de boucle en attente.
    Playback        Données « compilées » lues par le thread audio ; lecture en streaming.
    ShowGraph       Graphe temps réel (juce::AudioProcessorGraph) + transport.
    Nodes           Nodes internes : piste audio, piste MIDI, clic.
    PluginNode      Enveloppe de chaque plugin : actif / bypass / éteint, activité par chanson.
    MidiControl     MIDI learn : applique les CC aux paramètres assignés, sur le thread MIDI.
    Modules         Modules utilitaires : Level, Mixer, Router, Filter, Enregistreur, Macro ; prises
                    MIDI invisibles des entrées / sorties MIDI en plus.
    SampleLauncher  Touche de pad : samples décodés en mémoire, plages de vélocité.
    AudioEngine     Périphériques, plugins, thread disque, branchement du graphe.
    ShowEngine      Compile le show, tient le graphe à jour, navigation, tête de lecture.
  UI/               Fenêtre, transport, Show, Timeline, réglages ; Theme : palette, police, dessin
                    des contrôles (LookAndFeel).
Resources/
  Translations/     Tables de traduction (en.txt), intégrées à l'exécutable.
  Fonts/            Police Inter (intégrée à l'exécutable) et sa licence.
  Icons/            Icônes Lucide (.svg, intégrées à l'exécutable, appelées par leur nom : UI/Icons.h)
                    et leur licence.
Tests/              Tests des calculs musicaux et du transport (ctest).
```

**Le modèle est la source de vérité.** À chaque modification, `ShowEngine` le compile en données
immuables et les publie dans le graphe ; le thread audio les lit sans jamais attendre. L'ancienne
version est libérée quelques secondes plus tard.

**Le transport joue une entrée à la fois**, avec une position en secondes. Les entrées sont
celles de la setlist active, suivies d'une entrée de « prévisualisation » par chanson de la
bibliothèque (pour écouter une chanson hors setlist). Chaque bloc audio est
découpé aux frontières de chanson : enchaînement, boucle et arrêt sont exacts à l'échantillon,
sans intervention de l'interface.

**Le graphe** est un `juce::AudioProcessorGraph`, construit d'après le rack du modèle
(`RACK` : nodes et connexions). Les plugins sont instanciés une seule fois, à l'ouverture du
projet ou à leur ajout, et conservés tant que leur node existe. Leur état est recopié dans le
modèle à l'enregistrement et avant leur suppression (l'annulation les restaure avec leurs réglages).

**Lecture audio** : chaque événement est lu en streaming par un thread disque, avec conversion de
fréquence d'échantillonnage. Son début et le début de chaque partie en boucle qu'il couvre sont gardés
en mémoire (1,5 s) : lancement et rebouclage sont instantanés, sans silence. Un autre saut au milieu
d'un événement (clic dans la timeline) peut produire quelques millisecondes de silence le temps que le
disque rattrape.

## Points connus

- **Rapports de plantage** : si l'application plante, un rapport est écrit dans le dossier
  « Crashes » du dossier de données (`%APPDATA%\Raclette\Crashes`,
  `~/Library/Application Support/Raclette/Crashes`) : un `.txt` (version, module fautif, par
  exemple la DLL d'un plugin, pile d'appels, derniers éditeurs ouverts) et, sous Windows, un
  minidump `.dmp`. Le lancement suivant le signale et propose d'ouvrir le dossier. Pour lire un
  `.dmp` : l'ouvrir dans Visual Studio (Fichier > Ouvrir), avec le `.exe` et le `.pdb` de la même
  compilation, puis « Déboguer avec Natif uniquement ». Tous les plantages ne sont pas rattrapables
  (corruption du tas, plugins qui posent leur propre gestionnaire).

- Certains plugins (Vital, par exemple) déclarent leur sortie audio inactive par défaut : Raclette
  active leur bus principal au chargement. Les bus secondaires inactifs (sidechain, sorties
  multiples) restent inactifs.
- Au premier lancement de cette version, les réglages audio sont à refaire une fois
  (ils étaient auparavant stockés par Tracktion).
- Scan des plugins **hors processus** : chaque fichier est examiné par une copie de l'application
  lancée sans fenêtre. Un plugin qui la fait planter, ou qui la bloque plus d'une minute, est mis
  sur liste noire ; l'application continue. (Le débogueur de Visual Studio peut signaler ces
  copies : c'est normal.)
- Les fichiers audio déposés ou importés dans la timeline sont copiés dans « <show> - Médias » (un
  fichier identique déjà présent est réutilisé). Les chemins des médias (audio de la timeline,
  samples, sons du clic) sont enregistrés **relatifs au show**, avec des « / » : copier le dossier
  du show sur une autre machine (PC <-> Mac) suffit pour tout retrouver. Les anciens shows (chemins
  absolus) cherchent les fichiers manquants par leur nom dans les dossiers du show (« - Médias »,
  « - Samples », « - Enregistrements ») ; les enregistrer une fois les rend portables.
  « Enregistrer sous » ailleurs copie l'audio de la timeline à côté du nouveau show. « Fichier >
  Rassembler les médias… » copie toujours les samples et sons du clic restés hors du dossier du
  show (annulable).
- Pistes MIDI : un clip ne se raccourcit que par la fin (le début se déplace avec le clip). Les
  notes au-delà de la fin du clip sont conservées (grisées) mais non jouées.
- Enregistrement : fichiers WAV limités à 4 Go (environ 8 h en mono 48 kHz). Si le disque ne
  suit pas, des échantillons sont perdus mais l'audio n'est jamais bloqué.
- Blueprints : les assignations MIDI, cibles de LFO, automations et snapshots restent propres au
  projet et ne sont pas copiés. Un plugin absent de la machine arrive « introuvable » (en rouge),
  ses réglages conservés.
- Arrêt forcé : la remplaçante reprend les broches mémorisées au dernier chargement de la node ;
  les sorties MIDI en plus (Euclidean generator, enregistreur) ne passent rien pendant l'arrêt.
  Un snapshot recapturé pendant l'arrêt garde les valeurs déjà mémorisées pour cette node.
- Enregistreur, MIDI : fichiers `.mid` à 960 ticks par noire et 120 BPM (temps réel, pas de
  grille) ; SysEx non enregistré. Les sorties MIDI ne rejouent que pendant la relecture (pas de
  « thru » pendant l'enregistrement).
- Sample launcher : 32 voix au plus (la plus ancienne est volée), 10 minutes au plus par sample.
- Langue : les panneaux fournis par JUCE (réglages de l'interface audio dans l'onglet Audio / MIDI,
  liste et scan des plugins) restent en anglais. Les dossiers créés par l'application gardent leur
  nom français (« <show> - Enregistrements », « - Médias », « - Samples ») pour qu'un show retrouve
  ses fichiers quelle que soit la langue ; les entrées / sorties fixes du rack aussi, dans le fichier
  du show (elles sont traduites à l'affichage). Les noms donnés à la création (nouvelle chanson,
  module, show de démonstration) le sont dans la langue du moment.
- Valeurs MIDI affichées telles quelles, de 0 à 127 (Program Change, CC, notes), partout dans
  l'application : « PC 0 » est le premier programme. Seuls les canaux restent numérotés de 1 à 16.

## Feuille de route

1. ~~Socle, show, setlist, navigation, timeline audio~~
2. ~~Moteur maison : graphe temps réel, lecture exacte, clic WAV / MIDI, tempo progressif~~
3. ~~Rack : éditeur de nodes et de câbles, plugins, E/S hardware, nodes piste et clic~~
4. ~~Paramètres unifiés, MIDI learn, snapshots~~
5. ~~Modules utilitaires : Level, Mixer, Router, MIDI Filter~~
6. Timeline :
   - ~~ligne de contrôle : tempo, signature, snapshot posés librement ; priorité sur la section~~
   - ~~pistes MIDI avec éditeur (notes, vélocité, PC, CC, sustain)~~
   - ~~courbes d'automation sur n'importe quel paramètre du rack~~
7. ~~Console des entrées / sorties de l'interface ; enregistrement (par piste, et multipiste
   permanent comme node du rack)~~
8. Fiabilisation : ~~scan hors processus, mode panique, rassemblement des médias~~ ;
   préchargement (déjà assuré : chaque événement audio est mis en mémoire tampon dès la
   compilation, une chanson démarre sans attendre le disque)
