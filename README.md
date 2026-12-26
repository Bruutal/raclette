**English** · [Français](README.fr.md)

# **YES, it's vibe-coded, don't give me grief**

Frustrated that PreSonus/Fender never added automation to Studio One's wonderful Show Page, and unhappy with the competition (too rigid, too complex or too limited), I gave in to Claude's siren song and asked it to build the software of my dreams. And since I like lending my toys, here is the Raclette project.

### Who is Raclette for?
Gigging musicians who need:
- Backing tracks
- Audio processing with VST plugins
- Precise automation, on a timeline à la Reaper & co.
- Extensive external control through MIDI and/or keyboard events
- Tempo changes, time signature changes, looping / repeating sections
- A visual, intuitive way to connect devices and processing
- Multitrack recording of a performance

![The rack: plugins, modules and cables](docs/images/fr/rack.png)

![The timeline: parts, tempo, time signatures](docs/images/fr/timeline.png)

![The Show page: library, setlist, song and parts](docs/images/fr/show.png)

Everything below was written by Claude, and it's surely very interesting.

# Raclette

A hybrid stage tool: a Show page in the style of Studio One (setlist, songs, sections, timeline)
and a node rack in the style of Gig Performer. Built on **JUCE**, with its own audio engine.
Windows (ASIO) and macOS (universal binary, Apple Silicon / Intel). Interface in English or French.

## Download

Ready-to-use builds for Windows and macOS are on the
[Releases](https://github.com/Bruutal/raclette/releases) page: unzip and run, no installer. The
`README.txt` file in each zip explains how to get past the security warning on first launch (the
programs are not signed with a paid certificate).

## Requirements (to build it yourself)

- Git and CMake (4.2 or later with Visual Studio 2026)
- **Windows**: Visual Studio 2026 (or 2022) with the "Desktop development with C++" workload
- **macOS**: Xcode 15 or later
- **Windows**: Steinberg's ASIO SDK in `libs/asiosdk` (see below)

## Setup

### JUCE

Raclette no longer uses Tracktion Engine, only JUCE. Recommended method:

```powershell
git submodule add https://github.com/juce-framework/JUCE.git libs/JUCE
git submodule update --init --recursive
```

**Transition**: as long as `libs/JUCE` does not exist, the build uses the JUCE contained in the old
`libs/tracktion_engine` submodule, so an existing setup builds as is. Once `libs/JUCE` is added, the
old submodule can be removed:

```powershell
git submodule deinit -f libs/tracktion_engine
git rm -f libs/tracktion_engine
```

Then delete the `build` folder and run `cmake --preset windows-2026` again.

### ASIO (Windows)

Unzip Steinberg's SDK (https://www.steinberg.net/asiosdk) into `libs/asiosdk`, so that
`libs/asiosdk/common/iasiodrv.h` exists. Other location: `-DASIO_SDK_DIR=<path>`. Without ASIO:
`-DRACLETTE_ENABLE_ASIO=OFF`. The SDK is not versioned (`.gitignore`): releases download it
themselves (see **Publishing a release**). It is used under its GPLv3 licence.

## Building

Windows with Visual Studio 2026:
```powershell
cmake --preset windows-2026
cmake --build --preset windows-2026-debug
ctest --test-dir build\windows-2026 -C Debug --output-on-failure
.\build\windows-2026\Raclette_artefacts\Debug\Raclette.exe
```

With Visual Studio 2022: same commands with `windows` instead of `windows-2026`.

macOS (Apple Silicon), on a Mac with Xcode and CMake installed:
```bash
cmake --preset macos -DCMAKE_OSX_ARCHITECTURES=arm64   # without the option: universal arm64 + Intel binary
cmake --build --preset macos-release
open build/macos/Raclette_artefacts/Release/Raclette.app
```

## Publishing a release

Everything happens on GitHub (`.github/workflows/release.yml`), nothing to build locally:

1. Set the number in `CMakeLists.txt`: `project(Raclette VERSION 1.1.0)`, commit, push.
2. Push the matching tag (it must be identical, otherwise the release stops with a message):
   ```powershell
   git tag v1.1.0
   git push origin v1.1.0
   ```
3. Wait about twenty minutes (the repository's **Actions** tab): GitHub builds Windows (with ASIO,
   SDK downloaded from Steinberg) and macOS (universal binary), runs the tests, then creates the
   "Raclette 1.1.0" release with `Raclette-1.1.0-windows.zip` and `Raclette-1.1.0-macos.zip`. Each
   zip contains the program, `LICENSE.txt` and a `README.txt` / `LISEZMOI.txt` (first launch, licence).

Trial run without publishing: **Actions › release › Run workflow**; the zips can be downloaded at the
bottom of the run's page ("Artifacts"). A failed release is deleted on GitHub (release page ›
Delete), together with its tag: `git push --delete origin v1.1.0` then `git tag -d v1.1.0`.

The programs are not signed with a paid certificate: SmartScreen (Windows) and Gatekeeper (macOS)
warn on first launch, as explained in `README.txt`.

`.github/workflows/build.yml` checks on every `git push` (except tags) that everything builds and
the tests pass, without ASIO.

## Translating the interface

The code is written in French; every visible text goes through `ui::text ("…")` (interface) or
`rc::tr ("…")` (engine, model), which translate it with the table of the chosen language
(`Source/App/Translation.h`). The English table is `Resources/Translations/en.txt`, embedded in the
executable:

```
"Ajouter un plugin" = "Add a plugin"
```

One line per text, the key copied **exactly** (spaces included); `\n` for a line break, `\"` for a
quote. A text missing from the table stays in French. Every new visible text must be added to it.
Assembled fragments (`ui::text ("Supprimer ") + name`) are translated separately. For another
language: one more `xx.txt` table, plus its entry in `Translation.cpp` and the Preferences.

## Licence

Raclette is free software, under the **GNU AGPL v3** licence (`LICENSE` file): anyone may use,
copy, modify and share it, provided they share their changes under the same licence. Components:
- **JUCE** (https://juce.com), under the AGPLv3 licence;
- the **Inter** font (https://rsms.me/inter/), under the SIL Open Font License 1.1
  (`Resources/Fonts/LICENSE-Inter.txt`);
- **Lucide** icons (https://lucide.dev), under the ISC licence (`Resources/Icons/LICENSE-Lucide.txt`);
- Steinberg's **ASIO SDK**, under the GPLv3 licence (the open option of its dual licence).
  ASIO is a technology and trademark of Steinberg Media Technologies GmbH.

## Customising: name, company, icon

Everything is set at the top of `CMakeLists.txt`:
```cmake
set(APP_NAME    "Raclette")                     # displayed name, .exe / .app name, data folder
set(APP_COMPANY "Brutal")
set(APP_BUNDLE  "com.brutal.raclette")         # unique identifier, no spaces or accents
set(APP_ICON    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icon.png")
```
- Icon: a square PNG image (1024 × 1024 recommended) in `Resources/Icon.png`. JUCE derives the
  Windows (.ico) and macOS (.icns) icons from it.
- After a change: run the configuration again (`cmake --preset ...`), then rebuild.
- Changing `APP_NAME` also changes the data folder (settings, plugin list, blueprints): copy the
  old `%APPDATA%\<old name>` (or `~/Library/Application Support/<old name>`) folder under the new
  name to keep your settings.

## What the application does

- **Show**:
  - a **library** of the project's songs, independent of the setlists;
  - **several setlists** (new, rename, duplicate, delete), one of them active;
    a song can appear in several setlists;
  - **durations**: length of each song, start time from the beginning of the set,
    total length (a looping song counts as one pass);
  - each setlist row also shows the starting snapshot (camera icon), the tempo and the end
    action (square: stop, arrow: next, circular arrows: loop); in a narrow list, the snapshot
    then the tempo are hidden to leave room for the title;
  - songs (tempo, time signature, length, end action: stop / next / loop),
    parts with their own tempo and time signature, gradual tempo (accelerando / ritardando);
  - **loops**: a song (end action "Loop") or a part ("Loop the part", from its start to the next
    part) loops endlessly, sample-accurate. Each loop has its **exit** ("Loop exit" for the song,
    list under "Loop the part"):
    - *Exit immediately*: next part / song and stop act right away;
    - *Finish the loop before leaving* (during playback):
      - looping part: "Next part" leaves at the end of the current pass, "Stop" stops at the end
        of the pass; "Next song" ignores the loop and goes right away;
      - looping song: "Next song" moves on at the end of the pass, "Stop" stops at the end of the
        pass;
      - two presses of the same command within 2 s, **from the same source** (keyboard, MIDI
        through a macro, or interface buttons), act right away;
      - "Next part" on the last part follows the rules of "Next song";
      - "Previous song / part", a jump, "Go to" and panic ignore loops (and cancel a pending exit).
    A looping part lets playback through when the song's exit is pending. The transport bar and
    Live mode show the current loop and, in orange, the pending exit. If both the song and a part
    loop, the part (the innermost) decides;
  - a song that is not in the setlist can be edited and previewed (double-click one of its parts).
- **Timeline**: the song selected in the Show tab (it also follows the transport when the song
  changes). **Each song has its own tracks** (solo only applies within its song); older projects,
  with shared tracks, are converted on opening: a track used by several songs is duplicated for
  each of them, with its node and cables. Audio tracks, audio events (drag and drop, move, split,
  fades, gain, normalise), parts, playhead.
  - **Controls** lane under the ruler: tempo changes (gradual or not), time signature changes and
    snapshot recalls placed freely, without creating a part. Double-click the lane to create one
    (default values = those in effect at that point); drag to move (snapping; a time signature
    stays at the start of a bar); double-click a marker to edit it; right-click or Del to delete it.
    At the same position, these events take precedence over the part's.
  - **MIDI tracks** ("+ Track" → MIDI track): a rack node with a MIDI output, wired by default to
    "All outputs" on the MIDI outputs node (rewire it to a specific output or a VST instrument if
    needed). Output channel chosen in
    the track header; mute, solo, MIDI learn, snapshots.
  - **MIDI clips**: double-click a MIDI track to create a one-bar clip, drag to move, right edge
    for the length, right-click to rename / duplicate / delete. Dropped .mid files become clips
    (tracks and channels merged, the file's tempo ignored: the clip follows the song's tempo).
  - **MIDI editor** (double-click a clip): piano roll with a grid (1/4 to 1/32, triplets, free),
    add / delete by double-click, move and resize with the mouse, lasso, transpose with the arrow
    keys, quantize (Q), duplicate (Ctrl+D); velocity lane (paint with the mouse); controller lane:
    sustain, Program Change and every CC (a dot in the list marks a controller in use). Notes are
    auditioned while editing.
  - **Automation** ("+ Automation"): one lane per parameter, under the tracks, specific to each
    song. Any rack parameter: plugins ("Last touched" at the top of the list), modules, track
    volume / mute, click, bypass. Double-click to add a point, drag to move it (snapping, Alt to
    bypass it), double-click a point to type its value (in the parameter's unit: `-6 dB`,
    `1.2 kHz`, `On`…), right-click to delete it. Linear interpolation, value held before
    the first and after the last point. The header shows the current value and can disable the
    lane. During playback, automation takes precedence over snapshots; but it only writes the
    parameter while the curve moves: on a flat stretch, it stays adjustable by hand or via MIDI.
  - **"Snapshot recalls" lane** ("+ Automation", at the top of the menu): a lane dedicated to the
    song's snapshot recalls. Double-click or right-click to place one (snapped), drag to move it,
    double-click a recall to edit it, right-click or Del to delete it. Each coloured band shows
    the snapshot in effect until the next recall; the header shows the current snapshot. Unticking
    "Enabled" mutes every snapshot recall placed in the song (those of the parts remain). They are
    the same recalls as on the control track: while the lane exists, they are only shown on it; if
    it is deleted, they go back there.
  - During playback, a jump, a loop or stopping releases the notes being played (no stuck notes);
    after a jump, the latest CCs and Program Changes are sent again ("chase").
- **Console**: one strip per enabled input and output of the audio interface (the first 32
  physical channels in each direction). Inputs: gain, mute, solo; outputs: volume, mute; peak
  meters. Names are those of the rack pins. Right-click a strip: MIDI learn, recall by snapshots,
  reset to 0 dB. Automatable in the timeline ("+ Automation" > Console). Gains apply directly to
  the driver's stream, before and after the rack.
- **Recording**:
  - **timeline tracks**: "R" arms a track, "Rec" (transport bar) enables record mode; during
    playback, the armed tracks of the current song record. An audio track records what arrives on
    its input pins in the rack (wire the interface inputs to them): mono, or stereo if the 2nd pin
    is wired. "I" monitors the input. A MIDI track records what arrives on its MIDI input, and
    sends it back (thru) on its channel while armed.
  - a take ends when the transport stops or at the first jump (loop, next song, move); the next
    one starts immediately. Audio: 24-bit WAV file, replacing what was underneath on the track,
    interface latency compensated. MIDI: a clip of whole bars. One take = one undo step.
  - **multitrack recorder** ("Recorder" module in the rack): one file per input (mono or stereo, up
    to 32), as long as its "Recording" parameter is on, whatever the transport is doing. Left on
    in the project, it records as soon as the project opens. The parameter can be MIDI-assigned,
    recalled by snapshot, automated.
    Its window shows the session on a timeline (one lane per track) and plays it back, for
    rehearsals: "▶ Play back" or Space (the project does not start), a volume knob per track,
    mono output of the module, click in the timeline to locate. Playback is not possible while the
    project plays (which stops it) or while recording. Successive recordings extend the session's
    files; "Close recording" clears the timeline and the next one creates new files. The "Folder"
    list reloads an earlier recording to play it back; the "Name" field names the folder (when the
    session is created, or renamed when closed), with _002, _003… for duplicates.
    **MIDI inputs** (right-click > Configure… > "MIDI inputs", 0 to 16): each MIDI input becomes a
    track of the session (an orange lane in the timeline, one stroke per note) and a `.mid` file in
    the session folder ("09 MIDI 1.mid"…, after the WAVs). The module has as many MIDI outputs as
    inputs: during playback, MIDI track n plays on MIDI output n (wire it to an instrument to hear
    the take again). Extra MIDI inputs / outputs appear under the first one ("MIDI 1",
    "MIDI 2"…). A recorder can have no audio input at all (MIDI only). A reloaded folder also
    plays back its `.mid` files.
  - files go to "<project> - Enregistrements" next to the project (otherwise
    Documents/<name>/Enregistrements); one "<name> <date>" folder per multitrack session.
- **Panic** (transport bar button, Esc, Edit menu): stop, and silence everything on all 16
  channels (notes, sound, sustain) in plugins, MIDI tracks and every MIDI output of the interface; plugin
  internal buffers (reverb, delay tails) are cleared.
- **Shortcuts** (Shortcuts tab): play / stop, stop, start of song, previous / next song and part,
  click, record mode, panic, Live mode, next Live layout — reassignable, remembered, and active
  everywhere: every
  tab, the MIDI editor, plugin and parameter windows, Live mode (only a text field keeps its
  keys). Defaults: Space, Home, Page Up / Down, Ctrl + ← / →, K, Ctrl + R, Esc, F11, Shift + F11.
  In a loop set to finish, pressing Space, Page Down or Ctrl + → twice (within 2 s) leaves right
  away (see **loops**).
- **Live mode** ("Live" button, F11, Display menu): full screen for the stage. Current song in
  large type, part, position, tempo, beats of the bar, next part and bars remaining, next song in
  the setlist, a timeline of the parts scrolling under a fixed playhead in the centre.
- **Live layouts** (Display › Live layouts…): the Live view is made of freely placed widgets
  (each of the elements above, the "Exit" button), and also:
  - **Clock** (system time, seconds optional).
  - **Countdown** (festivals, fixed time slot): remaining time in large type, Start / Pause and
    Reset buttons (can be hidden). In the Live view, click the time to type the duration: "45"
    (minutes), "12:30", "1:15:00", then Enter. Orange then red below adjustable thresholds
    (5 and 1 min by default); after zero, counts the overrun (+mm:ss) or stays at zero. One
    countdown for the whole application (every Countdown widget shares it), duration
    remembered; "Countdown: start / pause" and "Countdown: reset" shortcuts (no default key,
    assign them in the Shortcuts tab).
  - **Full setlist**: numbers and durations (optional), current song highlighted (adjustable
    colour), songs already played dimmed (adjustable colour); the list scrolls to keep the current
    song visible (adjustable number of rows). Marking the current song, to combine: coloured
    background, arrow on the left, progress bar behind it (position in the song, adjustable
    colour).
  - **Meters**: inputs and / or outputs of the interface enabled in the Audio / MIDI tab (peak,
    -60 to +6 dB, 0 dB mark), every channel or a list ("1-2, 5"), vertical or horizontal,
    with the channel names (those of their rack pins).
  - **Parameter**: the state of a parameter of a rack node (bypass, a plugin or module
    parameter, force stop), as a knob, a fader, a LED (lit from half of the range) or the value
    alone; name (automatic "node · parameter" or custom) and value can be shown, indicator
    colour. Display only: nothing is adjusted from the Live view. The node is referred to by
    its name, since layouts are shared by every show: keeping the same node name from one show
    to another ("Guitar amp"…) keeps the widget working; a node missing from the open show is
    greyed out.
  - **Text**: free multi-line text, formatted with tags and filled with variables. "Edit the
    text…" (inspector) opens a window with a formatting bar (around the selection), the preview
    with real data and the list of every variable (double-click: insert). Settings: base size
    and font, horizontal and vertical alignment, bold, italic, colour.
    - Tags: `<b>bold</b>`, `<i>italic</i>`, `<u>underline</u>`, `<color=#ff8800>colour</color>`
      (or a name: `red`, `white`…), `<size=64>size</size>`, `<font=Arial>font</font>`. Sizes are
      in points for a 1080-pixel-high screen, and follow the actual screen size. An unknown tag
      stays as text.
    - Variables: `{{song.title}}`, `{{song.number}}`, `{{song.duration}}`,
      `{{song.remaining}}`, `{{part.name}}`, `{{part.next}}`, `{{part.barsToNext}}`,
      `{{position.bar}}`, `{{position.beat}}`, `{{tempo}}`, `{{signature}}`,
      `{{transport.state}}`, `{{loop.status}}`, `{{setlist.name}}`, `{{setlist.position}}`,
      `{{setlist.count}}`, `{{setlist.duration}}`, `{{nextSong.title}}`, `{{show.name}}`,
      `{{time}}`, `{{time.seconds}}`, `{{date}}`, `{{countdown}}`, and a parameter's value:
      `{{node:Node name.Parameter name}}` (e.g. `{{node:Guitar amp.Gain}}`, or `.Bypass`,
      `.Force stop`). An unknown variable is shown as is.
  - Dedicated editor: a preview in the screen's format (16:9, 16:10, 4:3, 21:9 or a connected
    screen), with real data. Drag a widget to move it, its handles to resize it, snapped to the
    grid (Alt: no snapping; Grid / Snap in the toolbar). "+ Add", widget list (tick box:
    visible), duplicate, delete, bring forward / send backward, right-click on a widget.
    Keyboard: arrows (one cell, Shift: five), Delete, Ctrl + D, Ctrl + Z / Ctrl + Y, Esc
    (deselect).
  - Widget settings (on the right): position and size in % of the screen, visible, colour
    ("Automatic": the original one); for texts: size (% of the widget's height), alignment, bold,
    italic.
    - **Frame** (every widget): background, border and its width, corner radius, inner margin
      (in points for a 1080-pixel-high screen). Colours with transparency.
    - **Colours** of the elements, depending on the widget: play / stop, first beat, timeline
      playhead and background, pending loop exit, countdown thresholds, meter levels and
      background, knob and fader track.
    - With nothing selected (click an empty spot of the preview, or Esc): **screen background**
      and grid of the layout.
  - Layouts belong to the application (not to the show): new, duplicate, rename, delete (to the
    bin), import / export a `.rclayout` file. Saved automatically; the Live view follows changes
    live.
  - "Default" (the original view) cannot be changed: duplicate it to customise it.
  - Layout in use: "Use live" in the editor, Display menu, or Shift + F11 (next layout,
    reassignable).
- **LFO** (LFO tab): sine, square, triangle; rate in beats (locked to the song position, free
  when stopped) or in Hz; amplitude, offset, phase. Each LFO drives one or more rack parameters,
  each within its own range (min / max).
- **Macro module**: triggered by a key, a MIDI message arriving on its input (note, CC press,
  Program Change) and / or its "Trigger" parameter (MIDI learn, automation). Actions in order:
  transport, go to a part / a setlist entry, recall a snapshot, send MIDI (on the module's
  output), bypass a plugin, click, panic, set a parameter. "Trigger now" to test. A macro key
  takes precedence over the shortcut on the same key.
- **Sequencer module** (MIDI modules): a drum-machine grid, up to 16 rows (one note each) and 32
  steps, resolution 1/4 to 1/32 (triplets included), note length, channel, velocity per cell.
- **Euclidean generator module** (MIDI modules): up to 16 independent circles; each splits a
  4-beat bar into n steps (time signature ignored), spreads k hits as evenly as possible, with
  rotation, note, velocity, channel. "All" output plus one MIDI output per circle in the rack.
  Number of circles: "Configure…".
  Both sequencers follow the transport (locked to the song) and go silent when stopped.
  "Listen" (in their window) plays the sequence without starting playback: tempo of the current
  song, from its start; stops when playback starts or when the window closes.
- **Volume to CC module** (MIDI modules): audio input (mono), MIDI output. The level (smoothed
  peak, in dB between "Floor" and 0 dB, after the input gain) becomes a CC between "Output min" and
  "Output max" (min > max: inverted). "Sends / s" limits the rate (ToneX…), "Smoothing" (ms)
  calms the variations, "Change threshold" (%) ignores small wobbles around the last value sent.
  Meter and last value sent in the window.
- **Velocity to CC module** (MIDI modules): each note played becomes a CC equal to its velocity
  (number of your choice, the note's channel or a fixed one); note-offs disappear, everything else
  passes through.
- **Comp module** (MIDI modules): note velocities go through a curve (logarithmic to
  exponential), between a floor and a ceiling; the curve is shown with the last note.
- **Sample launcher module** (audio modules): a single MPC-style pad.
  - A MIDI note (adjustable, or "Learn": the next note received), on one channel or all, triggers
    the pad's samples (WAV, MP3, AIFF, FLAC…), decoded into memory. Stereo output.
  - Several samples per pad, each with its own **velocity range** (and gain): a note plays every
    sample whose range contains its velocity (stacked layers, or one layer per dynamic). A velocity
    map shows the ranges and the last velocity played.
  - **Editing a sample** (pencil button): its waveform, on an axis that starts at the note. Drag
    the sound to **shift** it (or the "Offset" field, in ms): to the right, it starts later; to the
    left, its beginning is skipped. Volume **envelope** (0 to 100%): double-click to add a point,
    drag to move it, double-click a point to type its position and value, right-click to delete it.
    Wheel: scroll; Ctrl/Cmd + wheel: zoom. The file is never modified; everything can be undone.
    An edit cuts the pad's sounds that are playing.
  - Settings (parameters: MIDI learn, snapshots, automation): note, channel, volume, velocity
    controls volume, note-off stops the sound (otherwise the sample plays to the end), single voice.
  - **Drag and drop**: files dropped on the pad (in the rack or in the module's window) are added
    to it; dropped on the rack background, they create a new Sample launcher. Each file is
    **copied into the samples folder** ("<show> - Samples" next to the show, adjustable in the
    Preferences). If the same name already exists: identical content (MD5 checksum) -> the existing
    file is reused, no duplicate; different content -> copy named "name_002", "name_003"…
  - **Look**: the node is a pad (rubber, backlit face that lights up on every hit according to the
    velocity). Its colour is changed like any node's (orange by default); its text shows the note
    ("C1 · 36") or the text chosen in the module's window. Click the pad (module window): listen,
    louder at the top.
- **Click**: default sounds or WAV files (downbeat / other beats), MIDI output (channel, notes,
  velocities), settings through the "…" button next to "Click".
- **Rack**: the project's node graph. It follows the current song: tracks of other songs and
  plugins switched off in this one are hidden along with their cables ("Show all" to see them all).
  The tracks of each song occupy the same area of the rack.
  - **Performance mode** (checkbox in the rack's toolbar, remembered): turns off the rack
    animations (cables, pads), which then cost nothing at all. Even without it, only the cables
    that move are redrawn.
  - Nodes: the interface's audio and MIDI inputs / outputs (only the channels enabled in the
    Audio / MIDI tab appear), one node per timeline track, the click, the plugins.
  - **MIDI inputs / MIDI outputs**: one pin per MIDI device, named after it, plus a shared pin at
    the top: "All ports" (every input merged) and "All outputs" (sent to every ticked output). Each
    show remembers the devices it has seen, in order: an unplugged or unticked device keeps its
    place, its pin is hidden and its cables come back with it.
  - **Hardware modules** (right-click > "Add a hardware module": Audio input, Audio output, MIDI
    input, MIDI output): pipes to / from the interface and MIDI devices, to place anywhere in the
    rack (next to the chain they feed, for instance). "Ports…" (or double-click) picks the ports
    shown, one pin each, in the chosen order; **duplicates are allowed** (the same input can feed
    two chains, the same output receive several nodes, summed). MIDI: with two ports or more, a
    shared "All" pin plus one per port. A disabled or unplugged port keeps its pin, silent, and its
    cables. Practically no cost: audio goes straight through, no processing (hidden links to the fixed
    Audio inputs / outputs nodes), MIDI reads the per-device buffers already filled. No editor and
    no force stop for these modules.
  - Wiring: drag from one pin to another (round = audio, square = MIDI). Right-click a cable, or
    select it + Del, to delete it.
  - Plugins: right-click the background or "+ Plugin"; double-click for the editor; right-click
    for bypass, activity, rename, delete. Their settings are saved in the project.
  - **Node windows** (plugin and module editors, "Parameters and MIDI learn"): always above the main
    window (never hidden behind it), without covering other applications. Their stacking order no
    longer changes on its own (clicking inside, a plugin, the system): only opening a window or
    double-clicking its node in the rack brings it to the front (Windows).
  - **Colour**: right-click a node (or a selection) > "Colour…"; "Default colour" goes back to the
    type's colour (purple plugins, green modules, **red MIDI modules**…). Undoable.
  - **Force stop** (right-click a plugin or a module, or a selection): a bypass that fully unloads
    it from memory, for backup setups (a spare preamp ready in the rack, at no cost as long as it
    is not used). The node is replaced by a pass-through with the same pins (direct signal; an
    instrument goes silent), drawn greyed out with a dashed red frame and marked [force stopped].
    It is **not a parameter**: no MIDI learn, macro, snapshot, automation or LFO, absent from
    "Parameters and MIDI learn"; Ctrl+Z does not undo it. Only "Reactivate…" in the node's menu
    reloads it (confirmation asked both ways), with its settings, MIDI assignments and cables.
    Saved with the project.
  - Three states per plugin:
    - **active**: normal processing;
    - **bypass**: the plugin runs in bypass mode, which keeps reverb / delay tails;
    - **off**: the plugin is no longer called, zero CPU (effect: direct signal; synth: silence).
  - **Activity per song** (right-click > Activity…): "Always active", or only in the ticked songs.
    Elsewhere the plugin is off; it comes back on instantly, to the audio block, even in the middle
    of a transition. An "all notes off" is sent at every transition. The plugin stays loaded in
    memory (to unload it: "Force stop").
  - Right-click an interface input / output pin: rename it. The name belongs to the physical
    channel, and follows it even if other channels are enabled.
  - A new track is wired to outputs 1-2 by default. A missing plugin stays in the rack (in red)
    with its cables, so nothing is lost when the project is opened elsewhere.
  - **Navigation**: wheel = zoom around the mouse (pinch on a trackpad), hold the middle button =
    move the view, "Frame" = show all nodes. The zoom is shown bottom left; an opened project is
    framed automatically.
  - **Multiple selection**: drag on the background (rectangle), Shift or Ctrl-click to add /
    remove a node, Ctrl+A for all, Esc for none. The group moves as one (a single undo step), is
    duplicated (Ctrl+D, settings included) and deleted with Del or the right-click menu. Tracks
    and inputs / outputs are never deleted or copied.
  - **Animated cables**: a cable carrying signal lights up and pulses travel along it towards the
    input. Audio: brightness follows the output's peak level (-60 to 0 dB); MIDI: a flash for each
    message. Idle cables are slightly dimmed.
- **Blueprints**: groups of nodes reusable from one project to another.
  - Create: select nodes, right-click › "Save as blueprint…". Kept: the plugins and modules,
    their settings (full state), their configuration, pin names, their layout and the cables
    between them (not those to the rest of the rack). Activity per song is reset to "Always active"
    (songs belong to the project).
  - Insert: right-click the background (or "+ Plugin") › "Blueprints" section: the group arrives
    where you clicked, selected, ready to be moved and wired. Undoable in one go.
  - Manage: **Blueprints** tab (rename, delete to the bin, open the folder).
  - Stored outside projects, one `.rcblueprint` file per template (old `.lsblueprint` files are
    still read), in `%APPDATA%\<name>\Blueprints` (Windows) or
    `~/Library/Application Support/<name>/Blueprints` (macOS): they can be copied to another
    computer ("Refresh" re-reads the folder).
- **Parameters and MIDI learn**:
  - every rack setting is a parameter: plugin parameters, each plugin's bypass, each track's
    volume and mute, the click's on / off and volume;
  - right-click a node > "Parameters and MIDI learn…": filterable list, sliders, assignments, a
    "Learn…" button per parameter;
  - for a plugin: "MIDI learn: last touched parameter" (turn a knob in its interface, then
    assign); right-click a timeline track: learn its volume / mute;
  - the learn box listens for the next controller, then everything stays adjustable by hand:
    port (or all), channel (or all), CC number, absolute or toggle mode, min / max range;
  - CCs are applied as soon as they arrive, on the MIDI thread (no added latency); MIDI moves do
    not fill the undo history, assignments do.
- **Snapshots** (panel on the right of the Rack tab), like Quad Cortex scenes:
  - "Capture" stores the value of every rack parameter; "Update" captures again;
  - recall: double-click / "Recall", Program Change (PC 0 = 1st snapshot, channel and port of your
    choice), start of a song ("Snapshot at start" in the song editor), start of a part (in the
    part editor, ◆ in the timeline);
  - the recall is applied by the audio engine to the block, even in the middle of a transition;
    after a jump (double-click a part, next song…), the snapshot in effect at the new position is
    applied;
  - opt-in: only parameters ticked "Snap." (unticked by default) are recalled; "Include all /
    Exclude all" acts on the list shown (search included); a whole node can also be left out. All
    values are captured: ticking a parameter later does not require capturing again;
  - a snapshot stores the parameters exposed by plugins, not their unexposed internal state.
- **Modules** (right-click in the rack): "Add a hardware module" (see above) and two categories, "Add a module" (Level, Mixer, Router,
  Recorder, Sample launcher, Macro) and "Add a MIDI module" (Filter, Sequencer, Euclidean
  generator, Velocity to CC, Volume to CC, Comp; red by default). MIDI modules of an older project
  that still had their old default French names take the new ones on opening.
  Utility modules:
  - **Level**: volume, mute;
  - **Mixer**: monitor console, N inputs -> M outputs (the mixes). Each input has a mute and a send
    to each mix; each mix has its master volume and mute. Grid editor (one row per input, one
    column per mix, masters at the bottom). Default: 4 inputs, 2 mixes, sends at 0 dB;
  - **Router**: one input -> N outputs, a switch per output (10 ms fade, no clicks);
  - **Filter** (MIDI module): channel, notes / CC / PC with ranges, pitch bend, aftertouch, other
    messages;
  - inputs / outputs mono by default (stereo optional), adjustable count (right-click >
    Configure…, which only shows the settings that apply to the module); right-click a pin to name
    an input / output; double-click for the editor; every
    setting is a parameter (MIDI learn, snapshots) and is saved in the project.
- **Audio / MIDI**: driver, channels, buffer, MIDI inputs; **several MIDI outputs** to tick (each one
  has its pin on the rack's MIDI outputs node). The click notes go wherever their MIDI cable leads
  (by default: all outputs).
- **Plugins**: VST3 scan (+ AU on macOS), remembered.
- **Language**: English or French. By default ("Automatic"), the system's: French if Windows /
  macOS is set to French, English otherwise. Changed in File › Preferences › Language, applied at
  the next start.
- **Appearance**: dark theme with neutral greys, embedded Inter font (same look on Windows and
  macOS). The **accent colour** (selections, values, active tab) is chosen in File › Preferences ›
  Appearance: ready-made colours or a free picker, applied immediately.
  Vector icons (Lucide) in the toolbars.
  Module windows (Mixer, Recorder, sequencers, MIDI tools, Macro, Sample launcher) in a "plugin"
  style: raised knobs with a glowing arc, capped faders, lit buttons that glow.
- **Preferences** (File › Preferences…): where files are stored, the language, startup and the
  appearance.

  | Files | Default | Adjustable |
  |---|---|---|
  | Shows (`.rcshow`; old `.lsshow` files still open) | wherever you save them; suggested folder: `Documents/<name>` | yes (suggested folder) |
  | Recordings (tracks, multitrack recorder) | `<show> - Enregistrements`, next to the show; show not saved yet: `Documents/<name>/Enregistrements` | yes: next to the show or a fixed folder |
  | Blueprints | `<data>/Blueprints` | yes (copying the existing ones is offered) |
  | Live layouts (`.rclayout`) | `<data>/Layouts` | yes |
  | Samples (Sample launcher) | `<show> - Samples`, next to the show; show not saved yet: `Documents/<name>/Samples` | yes: next to the show or a fixed folder |
  | Timeline audio (copied on import) and collected media | `<show> - Médias`, next to the show; show not saved yet: copied at the first save | no |
  | Settings, scanned plugins, shortcuts | `<data>` = `%APPDATA%\<name>` (Windows), `~/Library/Application Support/<name>` (macOS) | no |

  `<name>` is the application's name (APP_NAME). A folder chosen on a missing drive is ignored
  (back to the default location). "Reopen the last show at startup" is also set here.
- `.rcshow` file (old `.lsshow` files are read), undo / redo, reopening of the last show.

### Shortcuts

| Key | Action |
|---|---|
| Space | Play / stop |
| Page Down / Up | Next / previous song |
| Ctrl (Cmd) + → / ← | Next / previous part |
| Ctrl (Cmd) + S, Shift + S, O, N | Save, save as, open, new |
| Ctrl (Cmd) + Z, Shift + Z or Y | Undo, redo |
| Del (timeline) | Delete the selected event |
| Del (rack) | Delete the selected cable or nodes |
| Ctrl (Cmd) + A / D (rack) | Select all / duplicate the selection |
| Wheel, middle-click (rack) | Zoom around the mouse, move the view |

## Musical conventions

- **Tempo is in quarter notes per minute**, as in DAWs. A 7/8 bar lasts 3.5 quarter notes: going
  from 4/4 to 7/8 at the same tempo keeps the eighth note at the same speed.
- The **beat** is the unit of the denominator (the eighth note in 7/8). The click marks each beat,
  with an accent at the start of the bar, and the counter shows "bar.beat".
- A **gradual tempo** changes linearly (in musical time) up to the next tempo change. The
  computation is exact (closed form), with no approximation or drift.

## Architecture

```
Source/
  App/              Settings, folders, interface language (Translation).
  Model/            The show (ValueTree): source of truth, undoable. Pure musical computations.
  Engine/
    TransportLogic  Pure, tested transport: splits each block at song and looping-part
                    boundaries; carries out pending loop exits.
    Playback        "Compiled" data read by the audio thread; streaming playback.
    ShowGraph       Real-time graph (juce::AudioProcessorGraph) + transport.
    Nodes           Internal nodes: audio track, MIDI track, click.
    PluginNode      Wrapper of each plugin: active / bypass / off, activity per song.
    MidiControl     MIDI learn: applies CCs to assigned parameters, on the MIDI thread.
    Modules         Utility modules: Level, Mixer, Router, Filter, Recorder, Macro; invisible MIDI
                    taps for extra MIDI inputs / outputs.
    SampleLauncher  Pad: samples decoded into memory, velocity ranges.
    AudioEngine     Devices, plugins, disk thread, graph hookup.
    ShowEngine      Compiles the show, keeps the graph up to date, navigation, playhead.
  UI/               Window, transport, Show, Timeline, settings; Theme: palette, font, drawing of
                    the controls (LookAndFeel).
Resources/
  Translations/     Translation tables (en.txt), embedded in the executable.
  Fonts/            Inter font (embedded in the executable) and its licence.
  Icons/            Lucide icons (.svg, embedded in the executable, called by name: UI/Icons.h) and
                    their licence.
Tests/              Tests of the musical computations and the transport (ctest).
```

**The model is the source of truth.** On every change, `ShowEngine` compiles it into immutable
data and publishes it to the graph; the audio thread reads it without ever waiting. The previous
version is released a few seconds later.

**The transport plays one entry at a time**, with a position in seconds. The entries are those of
the active setlist, followed by one "preview" entry per song of the library (to listen to a song
that is not in the setlist). Each audio block is split at song boundaries: transitions, loops and
stops are sample-accurate, without the interface getting involved.

**The graph** is a `juce::AudioProcessorGraph`, built from the model's rack (`RACK`: nodes and
connections). Plugins are instantiated only once, when the project opens or when they are added,
and kept as long as their node exists. Their state is copied into the model when saving and before
they are deleted (undo restores them with their settings).

**Audio playback**: each event is streamed by a disk thread, with sample-rate conversion. Its start
and the start of every looping part it covers are kept in memory (1.5 s): starting and looping back
are instant, with no gap. Any other jump into the middle of an event (click in the timeline) can
produce a few milliseconds of silence while the disk catches up.

## Known issues

- **Crash reports**: if the application crashes, a report is written to the "Crashes" folder of
  the data folder (`%APPDATA%\Raclette\Crashes`, `~/Library/Application Support/Raclette/Crashes`):
  a `.txt` (version, faulting module, e.g. a plugin DLL, call stack, last editors opened) and, on
  Windows, a `.dmp` minidump. The next launch says so and offers to open the folder. To read a
  `.dmp`: open it in Visual Studio (File > Open), with the `.exe` and `.pdb` of the same build,
  then "Debug with Native Only". Not every crash can be caught (heap corruption, plugins that
  install their own handler).

- Some plugins (Vital, for example) declare their audio output as inactive by default: Raclette
  enables their main bus when loading them. Inactive secondary buses (sidechain, multiple outputs)
  stay inactive.
- On the first launch of this version, the audio settings have to be set once more (they used to
  be stored by Tracktion).
- **Out-of-process** plugin scan: each file is checked by a copy of the application started
  without a window. A plugin that crashes it, or blocks it for more than a minute, is blacklisted;
  the application carries on. (Visual Studio's debugger may report these copies: that's normal.)
- Audio files dropped or imported in the timeline are copied into "<show> - Médias" (an identical
  file already there is reused). Media paths (timeline audio, samples, click sounds) are saved
  **relative to the show**, with "/": copy the show's folder to another machine (PC <-> Mac) and
  everything is found again. Older shows (absolute paths) look for missing files by name in the
  show's folders ("- Médias", "- Samples", "- Enregistrements"); save them once to make them
  portable. "Save as" elsewhere copies the timeline audio next to the new show. "File > Collect
  media…" still copies the samples and click sounds kept outside the show's folder (undoable).
- MIDI tracks: a clip can only be shortened from its end (the start moves with the clip). Notes
  beyond the end of the clip are kept (greyed out) but not played.
- Recording: WAV files are limited to 4 GB (about 8 h in mono at 48 kHz). If the disk can't keep
  up, samples are lost but the audio is never blocked.
- Blueprints: MIDI assignments, LFO targets, automation and snapshots belong to the project and are
  not copied. A plugin missing from the computer arrives as "not found" (in red), its settings
  kept.
- Force stop: the replacement takes the pins remembered when the node was last loaded; extra MIDI
  outputs (Euclidean generator, recorder) pass nothing during the stop. A snapshot captured again
  during the stop keeps the values already stored for that node.
- Recorder, MIDI: `.mid` files at 960 ticks per quarter note and 120 BPM (real time, no grid);
  SysEx is not recorded. The MIDI outputs only play during playback (no "thru" while recording).
- Sample launcher: 32 voices at most (the oldest is stolen), 10 minutes at most per sample.
- Language: the panels provided by JUCE (audio interface settings in the Audio / MIDI tab, plugin
  list and scan) are always in English. Folders created by the application keep their French names
  ("<show> - Enregistrements", "- Médias", "- Samples") so that a show finds its files whatever the
  language; so do the rack's fixed inputs / outputs, in the show file (they are translated on
  screen). Names given at creation (new song, module, demo show) are in the language of the moment.
- MIDI values are shown as is, from 0 to 127 (Program Change, CC, notes), throughout the
  application: "PC 0" is the first program. Only channels are numbered from 1 to 16.

## Roadmap

1. ~~Foundations, show, setlist, navigation, audio timeline~~
2. ~~Own engine: real-time graph, exact playback, WAV / MIDI click, gradual tempo~~
3. ~~Rack: node and cable editor, plugins, hardware I/O, track and click nodes~~
4. ~~Unified parameters, MIDI learn, snapshots~~
5. ~~Utility modules: Level, Mixer, Router, MIDI Filter~~
6. Timeline:
   - ~~control lane: tempo, time signature, snapshots placed freely; precedence over the section~~
   - ~~MIDI tracks with editor (notes, velocity, PC, CC, sustain)~~
   - ~~automation curves on any rack parameter~~
7. ~~Console of the interface inputs / outputs; recording (per track, and permanent multitrack as
   a rack node)~~
8. Reliability: ~~out-of-process scan, panic mode, media collection~~; preloading (already handled:
   each audio event is buffered as soon as it is compiled, a song starts without waiting for the
   disk)
