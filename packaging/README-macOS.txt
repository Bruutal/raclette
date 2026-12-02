Raclette for macOS (Apple Silicon and Intel, macOS 11 or later)
================================================================

Installation
------------
Drag Raclette.app into the Applications folder.

The program is not signed with an Apple certificate: on first launch, macOS refuses to open it
("Apple could not verify…"). To allow it, once:
- System Settings > Privacy & Security, at the bottom: "Open Anyway";
- or, in Terminal:
      xattr -dr com.apple.quarantine /Applications/Raclette.app

macOS will also ask for microphone access: accept, it is what lets Raclette use your audio
interface's inputs.

Then: Audio / MIDI tab to choose your interface, Plugins tab to scan your VST3 and Audio Unit
plugins. The interface follows your system language (English or French); change it in
File > Preferences > Language.

Licence
-------
Raclette is free software, under the GNU AGPL version 3 licence (see LICENSE.txt): you may use,
copy, modify and share it. The source code is at https://github.com/Bruutal/raclette

Raclette uses JUCE (https://juce.com), under the AGPLv3 licence.
