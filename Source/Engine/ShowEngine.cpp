#include "ShowEngine.h"
#include "Nodes.h"
#include "PluginNode.h"
#include "Modules.h"
#include "Macros.h"
#include "SequencerModules.h"
#include "SampleLauncher.h"
#include "MidiPorts.h"
#include "HardwareModules.h"
#include "Metering.h"
#include "../App/AppInfo.h"
#include <juce_cryptography/juce_cryptography.h>   // MD5 : samples identiques
#include "../App/Translation.h"

using namespace rc;

namespace
{
    constexpr juce::uint32 retireDelayMs = 3000;   // bien plus que la durée d'un bloc audio
    constexpr double streamBufferSeconds = 3.0;
    constexpr double preloadSeconds = 1.5;   // gardées en mémoire à chaque point de saut d'un événement audio

    float dbToGain (double db)   { return juce::Decibels::decibelsToGain ((float) db, -60.0f); }

    /** Certains plugins (Vital…) déclarent leur bus audio principal inactif par défaut : JUCE les
        charge alors sans aucun canal. On active le bus principal d'un sens qui n'a aucun canal
        (entrée : effets seulement, celle d'un instrument est en général un sidechain).
        À appeler avant prepareToPlay ; un refus du plugin laisse sa disposition d'origine. */
    void enableMainBuses (juce::AudioPluginInstance& plugin, bool isInstrument)
    {
        for (auto isInput : { false, true })
        {
            auto channels = isInput ? plugin.getTotalNumInputChannels() : plugin.getTotalNumOutputChannels();
            auto* bus = plugin.getBus (isInput, 0);

            if (channels > 0 || bus == nullptr || (isInput && isInstrument))
                continue;

            auto layout = plugin.getBusesLayout();
            (isInput ? layout.inputBuses : layout.outputBuses).getReference (0) = bus->getLastEnabledLayout();
            plugin.setBusesLayout (layout);
        }
    }
}

//==============================================================================
ShowEngine::ShowEngine (AudioEngine& a, juce::File workingDirectory)
    : audio (a), workingDir (std::move (workingDirectory))
{
    formatManager.registerBasicFormats();
    audio.getDeviceManager().addChangeListener (this);

    recordThread.startThread();
    newShow (true);
    startTimerHz (30);
}

ShowEngine::~ShowEngine()
{
    stopTimer();
    stopAllRecording (false);   // fichiers fermés proprement (gardés sur le disque)
    recordThread.stopThread (2000);
    cancelPendingUpdate();
    audio.getDeviceManager().removeChangeListener (this);

    if (show != nullptr)
        show->getState().removeListener (this);

    // Le graphe a été débranché du périphérique (AudioEngine::shutdown) :
    // plus aucun bloc audio ne lit ces données.
    audio.getGraph().setCompiledShow (nullptr);
    compiled.reset();
    retired.clear();
    streams.clear();
}

//==============================================================================
// Fichiers
//==============================================================================
void ShowEngine::newShow (bool withDemoContent)
{
    attach (withDemoContent ? Show::createDemo() : std::make_unique<Show>(), {});
}

bool ShowEngine::loadShow (const juce::File& file)
{
    auto xml = juce::parseXML (file);
    if (xml == nullptr)
        return false;

    auto root = juce::ValueTree::fromXml (*xml);
    auto showState = root.getChildWithName (ids::SHOW);

    if (! showState.isValid())
        return false;

    // Les fichiers des versions précédentes contiennent aussi l'état Tracktion : il est ignoré.
    auto state = showState.createCopy();
    resolveMediaPaths (state, file);
    attach (std::make_unique<Show> (state), file);
    return true;
}

//==============================================================================
// Chemins des médias : relatifs dans le fichier, absolus en mémoire
//==============================================================================
namespace
{
    const juce::Identifier* mediaProperties()
    {
        static const juce::Identifier properties[] = { ids::file, ids::accentFile, ids::beatFile, {} };
        return properties;
    }

    /** Absolu sur n'importe quel système (« C:\… », « \\serveur… », « /Users/… »). */
    bool looksAbsolute (const juce::String& path)
    {
        return path.startsWithChar ('/') || path.startsWithChar ('\\') || (path.length() >= 2 && path[1] == ':');
    }

    juce::String fileNameOf (const juce::String& path)
    {
        return path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
    }
}

void ShowEngine::makeMediaPathsRelative (juce::ValueTree tree, const juce::File& showFolder)
{
    for (auto* id = mediaProperties(); ! id->isNull(); ++id)
    {
        auto path = tree[*id].toString();

        if (path.isEmpty() || ! juce::File::isAbsolutePath (path))
            continue;

        // Toujours avec « / » : le même fichier se lit sur PC et sur Mac.
        auto relative = juce::File (path).getRelativePathFrom (showFolder);
        if (! juce::File::isAbsolutePath (relative))   // autre disque : impossible, reste absolu
            tree.setProperty (*id, relative.replaceCharacter ('\\', '/'), nullptr);
    }

    for (auto child : tree)
        makeMediaPathsRelative (child, showFolder);
}

void ShowEngine::resolveMediaPaths (juce::ValueTree tree, const juce::File& showFile)
{
    auto folder = showFile.getParentDirectory();
    auto name = showFile.getFileNameWithoutExtension();

    for (auto* id = mediaProperties(); ! id->isNull(); ++id)
    {
        auto path = tree[*id].toString();
        if (path.isEmpty())
            continue;

        if (! looksAbsolute (path))
        {
            tree.setProperty (*id, folder.getChildFile (path.replaceCharacter ('\\', '/')).getFullPathName(), nullptr);
            continue;
        }

        if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
            continue;

        // Ancien show (chemin absolu) ouvert sur une autre machine : on cherche le fichier, par
        // son nom, dans les dossiers du show.
        auto fileName = fileNameOf (path);

        for (auto& candidate : { getMediaFolder (showFile), showFile.getSiblingFile (name + " - Samples"),
                                 showFile.getSiblingFile (name + " - Enregistrements"), folder })
        {
            if (auto found = candidate.getChildFile (fileName); found.existsAsFile())
            {
                tree.setProperty (*id, found.getFullPathName(), nullptr);
                break;
            }
        }
    }

    for (auto child : tree)
        resolveMediaPaths (child, showFile);
}

void ShowEngine::copyTimelineMediaFor (const juce::File& newShowFile)
{
    auto showFolder = newShowFile.getParentDirectory();
    auto mediaFolder = getMediaFolder (newShowFile);

    for (int s = 0; s < show->getNumSongs(); ++s)
    {
        auto song = show->getSong (s);

        for (int e = 0; e < song.getNumEvents(); ++e)
        {
            auto event = song.getEvent (e);
            auto file = event.getFile();

            if (file == juce::File() || file.isAChildOf (showFolder) || ! file.existsAsFile())
                continue;

            if (auto copy = copyIntoFolder (file, mediaFolder); copy != juce::File())
                event.state.setProperty (ids::file, copy.getFullPathName(), nullptr);   // pas d'annulation : chemin technique
        }
    }
}

bool ShowEngine::saveShow (const juce::File& file)
{
    // L'état des plugins (réglages, presets) est recopié dans le modèle avant d'écrire.
    for (int i = 0; i < show->getNumRackNodes(); ++i)
        if (auto node = show->getRackNode (i); node.hasSavedState())
            capturePluginState (node.getId());

    // Audio de la timeline hors du dossier du show : copié à côté de lui (show autonome).
    copyTimelineMediaFor (file);

    auto state = show->getState().createCopy();
    makeMediaPathsRelative (state, file.getParentDirectory());

    juce::ValueTree root (ids::RACLETTE);
    root.setProperty (ids::version, 2, nullptr);
    root.appendChild (state, nullptr);

    auto xml = root.createXml();
    if (xml == nullptr || ! xml->writeTo (file))
        return false;

    showFile = file;
    sendSynchronousChangeMessage();
    return true;
}

juce::String ShowEngine::collectMedia()
{
    if (showFile == juce::File())
        return rc::tr ("Enregistrez d'abord le projet : les médias sont rassemblés à côté de son fichier.");

    auto projectFolder = showFile.getParentDirectory();
    auto mediaFolder = getMediaFolder (showFile);

    int copied = 0, alreadyInside = 0;
    juce::StringArray missing, failed;
    std::map<juce::String, juce::File> done;   // fichier d'origine -> copie (un fichier utilisé plusieurs fois n'est copié qu'une fois)

    // Copie d'un fichier ; renvoie le chemin à utiliser (vide : inchangé)
    auto collect = [&] (const juce::File& source) -> juce::File
    {
        if (source == juce::File())
            return {};

        if (source.isAChildOf (projectFolder))
        {
            ++alreadyInside;
            return {};
        }

        if (auto it = done.find (source.getFullPathName()); it != done.end())
            return it->second;

        if (! source.existsAsFile())
        {
            missing.addIfNotAlreadyThere (source.getFileName());
            return {};
        }

        auto target = mediaFolder.getChildFile (source.getFileName());

        // Même nom, contenu différent : on prend un autre nom.
        if (target.existsAsFile() && target.getSize() != source.getSize())
            target = target.getNonexistentSibling (false);

        if (! target.existsAsFile())
        {
            if (mediaFolder.createDirectory().failed() || ! source.copyFileTo (target))
            {
                failed.add (source.getFileName());
                return {};
            }

            ++copied;
        }

        done[source.getFullPathName()] = target;
        return target;
    };

    show->getUndoManager().beginNewTransaction();

    for (int s = 0; s < show->getNumSongs(); ++s)
    {
        auto song = show->getSong (s);

        for (int e = 0; e < song.getNumEvents(); ++e)
        {
            auto event = song.getEvent (e);
            if (auto target = collect (event.getFile()); target != juce::File())
                event.state.setProperty (ids::file, target.getFullPathName(), &show->getUndoManager());
        }
    }

    auto click = show->getClick();
    for (auto property : { ids::accentFile, ids::beatFile })
    {
        auto path = click.state[property].toString();
        if (path.isNotEmpty())
            if (auto target = collect (juce::File (path)); target != juce::File())
                click.state.setProperty (property, target.getFullPathName(), &show->getUndoManager());
    }

    // Samples des Sample launchers
    for (int n = 0; n < show->getNumRackNodes(); ++n)
    {
        auto node = show->getRackNode (n);

        for (int i = 0; i < node.getNumSamples(); ++i)
        {
            auto slot = node.getSample (i);
            if (auto target = collect (slot.file); target != juce::File())
                slot.state.setProperty (ids::file, target.getFullPathName(), &show->getUndoManager());
        }
    }

    juce::String report;
    report << juce::String (copied) << rc::tr (" fichier(s) copié(s) dans « ") << mediaFolder.getFileName()
           << rc::tr (" »");

    if (alreadyInside > 0)
        report << "\n" << juce::String (alreadyInside) << rc::tr (" utilisation(s) déjà dans le dossier du projet");

    if (! missing.isEmpty())
        report << "\n\n" << rc::tr ("Introuvables (à retrouver à la main) :\n") << missing.joinIntoString ("\n");

    if (! failed.isEmpty())
        report << "\n\n" << rc::tr ("Copie impossible :\n") << failed.joinIntoString ("\n");

    report << "\n\n" << rc::tr ("Enregistrez le projet pour conserver les nouveaux chemins.");
    return report;
}

void ShowEngine::attach (std::unique_ptr<Show> newShow, const juce::File& file)
{
    audio.getGraph().stop();
    stopAllRecording (false);   // l'ancien projet est abandonné ; les fichiers restent sur le disque

    if (show != nullptr)
        show->getState().removeListener (this);

    // Nouveau projet : tous les nodes du graphe sont recréés (les plugins
    // repartent de l'état enregistré dans le projet). D'abord, plus aucune
    // assignation MIDI ne doit pointer sur leurs paramètres.
    audio.getMidiControl().setMappings ({});
    audio.getGraph().setLfos ({});

    for (auto it = graphNodes.begin(); it != graphNodes.end();)
    {
        auto id = (it++)->first;
        removeGraphNode (id);
    }

    nodeErrors.clear();
    snapshotsDirty = true;

    show = std::move (newShow);
    showFile = file;
    show->getState().addListener (this);

    cancelPendingUpdate();
    lastActiveSetlistId = {};
    lastEntrySongIds.clear();
    compile();
    audio.getGraph().locate (0, 0.0);
    updatePlayheadInfo();

    focusedSongId = lastTransportSongId = currentSong().getId();

    sendSynchronousChangeMessage();
}

//==============================================================================
// Compilation : modèle -> données immuables pour le thread audio
//==============================================================================
void ShowEngine::compile()
{
    const juce::ScopedValueSetter<bool> inCompile (compiling, true);

    // D'abord le graphe : les tables de snapshots ont besoin des paramètres des nodes.
    syncRack();

    auto result = std::make_shared<playback::CompiledShow>();
    usedStreamKeys.clear();

    // --- Pistes -------------------------------------------------------------------
    std::map<juce::String, int> trackIndexById;

    // Les pistes de toutes les chansons ; le solo ne vaut que dans la chanson de la piste.
    for (int s = 0; s < show->getNumSongs(); ++s)
    {
        auto song = show->getSong (s);
        auto anySolo = false;

        for (int i = 0; i < song.getNumTracks(); ++i)
            anySolo = anySolo || song.getTrack (i).isSolo();

        for (int i = 0; i < song.getNumTracks(); ++i)
        {
            auto track = song.getTrack (i);
            trackIndexById[track.getId()] = (int) result->tracks.size();
            result->tracks.push_back ({ track.getId(), dbToGain (track.getVolumeDb()), track.isMuted(), track.isSolo(),
                                        track.isMidi(), track.getMidiChannel(), ! anySolo || track.isSolo(),
                                        track.isArmed(), track.isMonitoring() });
        }
    }

    // Parties en boucle d'une chanson : de leur début au début de la suivante (ou à la fin).
    auto partLoopsOf = [] (const Song& song, double lengthSeconds)
    {
        std::vector<transport::PartLoop> loops;
        auto timeline = song.getTimeline();

        for (int p = 0; p < song.getNumParts(); ++p)
        {
            auto part = song.getPart (p);
            if (! part.isLoop())
                continue;

            auto start = song.beatToSeconds (timeline.barToBeat (part.getBar()));
            auto end = p + 1 < song.getNumParts() ? song.beatToSeconds (timeline.barToBeat (song.getPart (p + 1).getBar()))
                                                  : lengthSeconds;
            end = juce::jmin (end, lengthSeconds);

            if (end - start > 1.0e-3)
                loops.push_back ({ p, start, end });
        }

        return loops;
    };

    // --- Chansons -----------------------------------------------------------------
    std::map<juce::String, int> songIndexById;

    for (int i = 0; i < show->getNumSongs(); ++i)
    {
        auto song = show->getSong (i);

        playback::CompiledSong compiledSong;
        compiledSong.tempo         = song.getTempoPoints();
        compiledSong.timeline      = song.getTimeline();
        compiledSong.lengthSeconds = song.getLengthInSeconds();
        compiledSong.eventsByTrack.resize (result->tracks.size());

        auto songLoops = partLoopsOf (song, compiledSong.lengthSeconds);

        // Points de rappel de snapshot : début de chanson, puis débuts de parties.
        if (auto index = show->indexOfSnapshot (song.getSnapshotId()); index >= 0)
            compiledSong.recalls.push_back ({ 0.0, index });

        for (int p = 0; p < song.getNumParts(); ++p)
        {
            auto part = song.getPart (p);
            auto index = show->indexOfSnapshot (part.getSnapshotId());

            if (index >= 0 && part.getBar() < song.getLengthBars())
                compiledSong.recalls.push_back ({ song.beatToSeconds (compiledSong.timeline.barToBeat (part.getBar())), index });
        }

        // Piste de contrôle en dernier : à position égale, elle l'emporte (tri stable).
        // (Ligne « Snapshots » désactivée : ces appels sont coupés.)
        for (int c = 0; c < (song.areSnapshotCallsEnabled() ? song.getNumControls() : 0); ++c)
        {
            auto control = song.getControl (c);
            auto index = show->indexOfSnapshot (control.getSnapshotId());

            if (control.getKind() == ControlEvent::Kind::snapshot && index >= 0 && control.getBar() < song.getLengthBars())
                compiledSong.recalls.push_back ({ song.beatToSeconds (song.getControlBeat (control, compiledSong.timeline)), index });
        }

        std::stable_sort (compiledSong.recalls.begin(), compiledSong.recalls.end(),
                          [] (const playback::RecallPoint& a, const playback::RecallPoint& b) { return a.seconds < b.seconds; });

        for (int e = 0; e < song.getNumEvents(); ++e)
        {
            auto event = song.getEvent (e);
            auto it = trackIndexById.find (event.getTrackId());

            if (it == trackIndexById.end() || ! song.getTrackById (event.getTrackId()).isValid())
                continue;   // piste inconnue, ou d'une autre chanson

            auto start  = song.beatToSeconds (event.getStartBeat());
            auto length = juce::jmin (event.getLength(), compiledSong.lengthSeconds - start);   // pas de débordement

            if (length <= AudioEvent::minLength)
                continue;

            // Points où la lecture peut sauter dans l'événement : son début (lancement,
            // boucle de chanson) et le début des parties en boucle qu'il couvre.
            // Ces passages sont gardés en mémoire : aucun silence le temps que le disque suive.
            std::vector<double> jumpPoints { 0.0 };

            for (auto& loop : songLoops)
                if (loop.start > start + 1.0e-3 && loop.start < start + length)
                    jumpPoints.push_back (loop.start - start);

            auto stream = getStream (event, jumpPoints);
            if (stream == nullptr)
                continue;   // fichier manquant ou illisible : signalé dans la timeline

            compiledSong.eventsByTrack[(size_t) it->second].push_back ({ stream, start, length,
                                                                         dbToGain (event.getGainDb()),
                                                                         event.getFadeIn(), event.getFadeOut() });
        }

        compileMidiClips (song, compiledSong, *result, trackIndexById);

        songIndexById[song.getId()] = i;
        result->songs.push_back (std::move (compiledSong));
    }

    // --- Entrées jouables ----------------------------------------------------------
    // D'abord la setlist active, puis une entrée de « prévisualisation » par chanson
    // de la bibliothèque : on peut ainsi écouter une chanson hors setlist.
    auto numEntries = show->getSetlistSize();
    juce::StringArray entrySongIds;

    for (int e = 0; e < numEntries; ++e)
    {
        auto song = show->getSetlistSong (e);
        auto it = songIndexById.find (song.getId());
        auto songIndex = it != songIndexById.end() ? it->second : -1;
        auto length = songIndex >= 0 ? result->songs[(size_t) songIndex].lengthSeconds : 0.0;

        result->entrySongs.push_back (songIndex);
        result->entryTimings.push_back ({ length,
                                          (int) song.getEndAction(),
                                          e + 1 < numEntries ? e + 1 : -1,
                                          songIndex >= 0 ? partLoopsOf (song, length) : std::vector<transport::PartLoop>() });
        entrySongIds.add (song.getId());
    }

    for (int i = 0; i < show->getNumSongs(); ++i)
    {
        auto song = show->getSong (i);
        auto loops = song.getEndAction() == EndAction::loop;
        auto length = result->songs[(size_t) i].lengthSeconds;

        result->entrySongs.push_back (i);
        result->entryTimings.push_back ({ length, loops ? transport::endLoop : transport::endStop, -1,
                                          partLoopsOf (song, length) });
        entrySongIds.add (song.getId());
    }

    // --- Clic ---------------------------------------------------------------------
    auto click = show->getClick();
    auto& c = result->click;
    c.enabled        = click.isEnabled();
    c.audioEnabled   = click.isAudioEnabled();
    c.gain           = dbToGain (click.getVolumeDb());
    c.accent         = getClickSample (click.getAccentFile(), true);
    c.beat           = getClickSample (click.getBeatFile(), false);
    c.midiEnabled    = click.isMidiEnabled();
    c.midiChannel    = click.getMidiChannel();
    c.accentNote     = click.getAccentNote();
    c.beatNote       = click.getBeatNote();
    c.accentVelocity = (juce::uint8) click.getAccentVelocity();
    c.beatVelocity   = (juce::uint8) click.getBeatVelocity();

    // --- Activité des plugins par chanson ---------------------------------------------
    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);

        if (! node.isPlugin() || node.isAlwaysActive())
            continue;

        playback::CompiledShow::PluginActivity activity;
        activity.nodeId = node.getId();

        for (int songIndex = 0; songIndex < show->getNumSongs(); ++songIndex)
            activity.activeBySong.push_back (node.isActiveInSong (show->getSong (songIndex).getId()) ? 1 : 0);

        result->pluginActivity.push_back (std::move (activity));
    }

    // --- Automation ----------------------------------------------------------------------
    compileAutomation (*result);

    // --- Snapshots ---------------------------------------------------------------------
    if (snapshotsDirty)
        buildSnapshotTables();

    result->snapshotNodes = snapshotTables;
    result->numSnapshots = show->getNumSnapshots();

    audio.getMidiControl().setProgramChangeRecall (show->isSnapshotPcEnabled(), show->getSnapshotPcChannel(),
                                                   show->getSnapshotPcDevice(), &audio.getGraph().snapshotRequest);

    // --- Publication ----------------------------------------------------------------
    // Avant de publier : quelle chanson joue, et à quelle entrée la retrouver ensuite ?
    auto& graph = audio.getGraph();
    auto state = graph.getTransportState();
    auto playingSongId = lastEntrySongIds[state.entry];
    auto activeSetlistId = show->getActiveSetlist().getId();

    graph.setCompiledShow (result.get());

    if (compiled != nullptr)
        retired.push_back ({ compiled, juce::Time::getMillisecondCounter() });

    compiled = result;

    if (activeSetlistId != lastActiveSetlistId)
    {
        // Changement de setlist : on repart du début de la nouvelle.
        if (lastActiveSetlistId.isNotEmpty())
        {
            graph.stop();
            graph.locate (0, 0.0);
        }
    }
    else if (playingSongId.isNotEmpty() && entrySongIds[state.entry] != playingSongId)
    {
        // La setlist a été modifiée (insertion, suppression, réordonnancement) :
        // on garde la chanson en cours, à la même position.
        auto entry = show->findSetlistEntry (playingSongId);

        if (entry < 0)
            if (auto songIndex = show->indexOfSong (show->getSongById (playingSongId)); songIndex >= 0)
                entry = numEntries + songIndex;   // retirée de la setlist : on continue en prévisualisation

        if (entry >= 0)
            graph.locate (entry, state.seconds);   // (chanson supprimée : rien à garder)
    }

    lastActiveSetlistId = activeSetlistId;
    lastEntrySongIds = entrySongIds;

    // Les lecteurs inutilisés restent vivants tant qu'une version retirée les référence.
    for (auto it = streams.begin(); it != streams.end();)
    {
        auto stillNeeded = usedStreamKeys.count (it->first) > 0 || it->second.use_count() > 1;
        it = stillNeeded ? std::next (it) : streams.erase (it);
    }
}

void ShowEngine::compileMidiClips (const Song& song, playback::CompiledSong& compiledSong,
                                   const playback::CompiledShow& result, const std::map<juce::String, int>& trackIndexById)
{
    compiledSong.midiByTrack.resize (result.tracks.size());
    auto songEndBeat = song.getLengthInBeats();

    for (int c = 0; c < song.getNumMidiClips(); ++c)
    {
        auto clip = song.getMidiClip (c);
        auto it = trackIndexById.find (clip.getTrackId());

        if (it == trackIndexById.end() || ! result.tracks[(size_t) it->second].midi
             || ! song.getTrackById (clip.getTrackId()).isValid())
            continue;

        auto& track = compiledSong.midiByTrack[(size_t) it->second];
        auto channel = result.tracks[(size_t) it->second].midiChannel;
        auto clipStart = clip.getStartBeat();
        auto clipEnd = juce::jmin (clipStart + clip.getLengthBeats(), songEndBeat);   // coupé à la fin de la chanson
        auto content = clip.getContent();

        // Empreinte du contenu : l'audio relâche les notes en cours s'il change pendant la lecture.
        auto clipHash = (clip.getData() + "|" + juce::String (clipStart, 6) + "|"
                           + juce::String (clipEnd, 6) + "|" + juce::String (channel)).hashCode64();
        track.contentHash = (juce::int64) ((juce::uint64) track.contentHash * 31u + (juce::uint64) clipHash);

        auto& tempo = compiledSong.tempo;   // déjà calculé : beatToSeconds de Song le recalculerait à chaque appel

        auto add = [&track, &tempo] (double beat, juce::uint8 order, juce::uint8 b0, juce::uint8 b1, juce::uint8 b2)
        {
            playback::CompiledMidiEvent event;
            event.seconds = musical::beatToSeconds (tempo, beat);
            event.order = order;
            event.bytes[0] = b0;
            event.bytes[1] = b1;
            event.bytes[2] = b2;
            track.events.push_back (event);
        };

        auto ch = (juce::uint8) (juce::jlimit (1, 16, channel) - 1);

        for (auto& note : content.notes)
        {
            auto on = clipStart + note.beat;
            auto off = juce::jmin (on + note.length, clipEnd);

            if (note.beat < 0.0 || on >= clipEnd || off <= on)
                continue;

            add (on,  playback::CompiledMidiEvent::noteOn,  (juce::uint8) (0x90 | ch), (juce::uint8) note.pitch, (juce::uint8) note.velocity);
            add (off, playback::CompiledMidiEvent::noteOff, (juce::uint8) (0x80 | ch), (juce::uint8) note.pitch, 0);
        }

        for (auto& control : content.controls)
        {
            auto at = clipStart + control.beat;

            if (control.beat < 0.0 || at >= clipEnd)
                continue;

            if (control.controller == midi::programChange)
                add (at, playback::CompiledMidiEvent::program, (juce::uint8) (0xc0 | ch), (juce::uint8) control.value, 0);
            else
                add (at, playback::CompiledMidiEvent::controller, (juce::uint8) (0xb0 | ch),
                     (juce::uint8) control.controller, (juce::uint8) control.value);
        }
    }

    for (auto& track : compiledSong.midiByTrack)
        std::stable_sort (track.events.begin(), track.events.end());
}

void ShowEngine::updateConsoleChannelMap()
{
    // Canal du tampon du pilote (canaux activés seulement) -> canal physique de l'interface.
    auto& console = audio.getGraph().console;
    auto* device = audio.getDeviceManager().getCurrentAudioDevice();

    auto fill = [] (std::atomic<int>* map, const juce::BigInteger& active)
    {
        int index = 0;

        for (int physical = 0; physical <= active.getHighestBit() && index < ShowGraph::Console::maxMapped; ++physical)
            if (active[physical])
                map[index++] = physical < ShowGraph::Console::maxChannels ? physical : -1;

        while (index < ShowGraph::Console::maxMapped)
            map[index++] = -1;
    };

    fill (console.inputMap,  device != nullptr ? device->getActiveInputChannels()  : juce::BigInteger());
    fill (console.outputMap, device != nullptr ? device->getActiveOutputChannels() : juce::BigInteger());
}

//==============================================================================
// Enregistrement
//==============================================================================
void ShowEngine::setRecordEnabled (bool shouldRecord)
{
    recordEnabled = shouldRecord;
    manageRecording();
}

bool ShowEngine::isRecording() const
{
    for (auto& session : recorderSessions)
        if (session.second->recording)
            return true;

    for (auto& take : takes)
        if (take->position().hasStarted() && ! take->position().hasEnded())
            return true;

    return false;
}

std::vector<ShowEngine::RecordingInfo> ShowEngine::getActiveRecordings()
{
    std::vector<RecordingInfo> result;

    for (auto& take : takes)
    {
        auto& position = take->position();
        if (! position.hasStarted() || position.hasEnded())
            continue;

        if (auto song = show->getSongById (take->songId); song.isValid())
            result.push_back ({ take->trackId, song.secondsToBeat (position.getStartSeconds()) });
    }

    return result;
}

juce::File ShowEngine::getRecordingFolder() const
{
    // Réglable dans Fichier › Préférences : à côté du show (par défaut), ou un dossier fixe.
    if (app::recordingsNextToProject() && showFile != juce::File())
        return showFile.getSiblingFile (showFile.getFileNameWithoutExtension() + " - Enregistrements");

    return app::recordingsFolder();
}

juce::File ShowEngine::makeTakeFile (const juce::String& songName, const juce::String& trackName) const
{
    auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    auto name = juce::File::createLegalFileName (songName + " - " + trackName + " - " + stamp);
    return getRecordingFolder().getChildFile (name + ".wav").getNonexistentSibling (false);
}

void ShowEngine::manageRecording()
{
    if (! recordEnabled)
    {
        if (! takes.empty())
            finishTakes (true);
        return;
    }

    bool anyStarted = false, anyEnded = false;

    for (auto& take : takes)
    {
        if (take->midi != nullptr)
            take->midi->collect();   // vide la file régulièrement

        anyStarted = anyStarted || take->position().hasStarted();
        anyEnded = anyEnded || take->position().hasEnded();
    }

    // Fin de prise : arrêt du transport, ou saut (boucle, chanson suivante, déplacement)
    if (anyStarted && (! isPlaying() || anyEnded))
    {
        finishTakes (true);
        return;   // de nouvelles prises seront préparées au passage suivant
    }

    prepareTakes();
}

void ShowEngine::prepareTakes()
{
    // Prises préparées à l'avance pour les pistes armées de la chanson en cours : elles
    // démarrent au premier bloc joué, sans délai.
    auto song = currentSong();
    auto* device = audio.getDeviceManager().getCurrentAudioDevice();

    juce::String signature;
    if (song.isValid() && device != nullptr)
    {
        signature << song.getId() << "|" << device->getCurrentSampleRate();
        for (int i = 0; i < song.getNumTracks(); ++i)
            if (song.getTrack (i).isArmed())
                signature << "|" << song.getTrack (i).getId();
    }

    for (auto& take : takes)
        if (take->position().hasStarted())
            return;   // une prise est en cours : on n'y touche pas

    if (signature == takesSignature)
        return;

    finishTakes (false);   // préparées pour une autre configuration : supprimées
    takesSignature = signature;

    if (! song.isValid() || device == nullptr)
        return;

    auto sampleRate = device->getCurrentSampleRate();

    for (int i = 0; i < song.getNumTracks(); ++i)
    {
        auto track = song.getTrack (i);
        if (! track.isArmed())
            continue;

        auto take = std::make_unique<TrackTake>();
        take->trackId = track.getId();
        take->songId = song.getId();
        auto nodeId = rack::trackNodeId (track.getId());

        if (track.isMidi())
        {
            take->midi = std::make_unique<recording::MidiTake>();

            if (auto* node = dynamic_cast<nodes::MidiTrackNode*> (getProcessor (nodeId)))
                node->setTake (take->midi.get());
        }
        else
        {
            // Stéréo si la deuxième broche d'entrée de la piste est câblée, sinon mono.
            int channels = 1;
            for (int c = 0; c < show->getNumConnections(); ++c)
                if (auto connection = show->getConnection (c); connection.getDestNode() == nodeId && connection.getDestChannel() == 1)
                    channels = 2;

            take->audio = std::make_unique<recording::TakeWriter> (recordThread);

            if (! take->audio->open (makeTakeFile (song.getName(), track.getName()), sampleRate, channels))
                continue;   // dossier inaccessible : pas de prise pour cette piste

            if (auto* node = dynamic_cast<nodes::TrackNode*> (getProcessor (nodeId)))
                node->setTake (take->audio.get());
        }

        takes.push_back (std::move (take));
    }
}

void ShowEngine::detachTake (TrackTake& take)
{
    auto* processor = getProcessor (rack::trackNodeId (take.trackId));

    if (auto* node = dynamic_cast<nodes::TrackNode*> (processor))
        node->setTake (nullptr);
    else if (auto* midiNode = dynamic_cast<nodes::MidiTrackNode*> (processor))
        midiNode->setTake (nullptr);
}

void ShowEngine::finishTakes (bool commitToShow)
{
    // D'abord, plus aucune node ne doit écrire dans ces prises.
    for (auto& take : takes)
        detachTake (*take);

    auto anyToCommit = false;
    for (auto& take : takes)
        anyToCommit = anyToCommit || take->position().hasStarted();

    if (commitToShow && anyToCommit)
        show->getUndoManager().beginNewTransaction();   // toutes les prises = une étape d'annulation

    for (auto& take : takes)
    {
        auto started = take->position().hasStarted();

        if (take->audio != nullptr)
        {
            take->audio->close();

            if (! started || take->audio->getNumSamples() == 0)
                take->audio->discard();
            else if (commitToShow)
                commitAudioTake (*take);
            // sinon : le fichier reste sur le disque, sans événement
        }
        else if (take->midi != nullptr && started && commitToShow)
        {
            take->midi->collect();
            commitMidiTake (*take);
        }
    }

    takes.clear();
    takesSignature = {};
}

void ShowEngine::commitAudioTake (TrackTake& take)
{
    auto song = show->getSongById (take.songId);
    auto& writer = *take.audio;

    if (! song.isValid() || ! song.getTrackById (take.trackId).isValid())
        return;   // piste supprimée entre-temps : le fichier reste sur le disque

    auto sampleRate = writer.getSampleRate();

    // Compensation de latence : ce qui est capté à l'instant t a été joué en écoutant le
    // son sorti (latence de sortie) et a mis la latence d'entrée à arriver.
    double latency = 0.0;
    if (auto* device = audio.getDeviceManager().getCurrentAudioDevice())
        latency = (device->getInputLatencyInSamples() + device->getOutputLatencyInSamples()) / sampleRate;

    auto start = writer.position.getStartSeconds() - latency;
    auto offset = 0.0;

    if (start < 0.0)
    {
        offset = -start;
        start = 0.0;
    }

    auto length = (double) writer.getNumSamples() / sampleRate - offset;
    if (length <= AudioEvent::minLength)
        return;

    // Remplace ce qui était sous la prise sur cette piste (les autres prises restent intactes).
    song.clearAudioRange (take.trackId, start, start + length);

    auto event = song.addAudioEvent (take.trackId, writer.getFile(), song.secondsToBeat (start), length);
    event.setOffset (offset);
}

void ShowEngine::commitMidiTake (TrackTake& take)
{
    auto song = show->getSongById (take.songId);
    auto track = song.isValid() ? song.getTrackById (take.trackId) : Track();
    auto& events = take.midi->received;

    if (! track.isValid() || events.empty())
        return;

    double latency = 0.0;
    if (auto* device = audio.getDeviceManager().getCurrentAudioDevice())
        latency = device->getOutputLatencyInSamples() / juce::jmax (1.0, device->getCurrentSampleRate());

    // Le clip couvre la prise, de mesure entière en mesure entière.
    auto timeline = song.getTimeline();
    auto startBeat = song.secondsToBeat (take.midi->position.getStartSeconds());
    auto endBeat = song.secondsToBeat (take.midi->position.getEndSeconds());
    auto clipStart = timeline.barToBeat (timeline.beatToBarBeat (juce::jmax (0.0, startBeat)).bar);

    auto endBar = timeline.beatToBarBeat (juce::jmax (0.0, endBeat)).bar;
    auto clipEnd = timeline.barToBeat (endBar);
    if (clipEnd < endBeat - 1.0e-6)
        clipEnd = timeline.barToBeat (endBar + 1);
    clipEnd = juce::jmax (clipEnd, clipStart + timeline.beatsPerBarAt (0));

    midi::Content content;
    double noteStart[128];
    int noteVelocity[128];
    std::fill (std::begin (noteStart), std::end (noteStart), -1.0);
    std::fill (std::begin (noteVelocity), std::end (noteVelocity), 0);

    auto closeNote = [&] (int pitch, double beat)
    {
        if (noteStart[pitch] < 0.0)
            return;

        content.notes.push_back ({ noteStart[pitch] - clipStart, juce::jmax (1.0 / 64.0, beat - noteStart[pitch]),
                                   pitch, noteVelocity[pitch] });
        noteStart[pitch] = -1.0;
    };

    for (auto& e : events)
    {
        auto message = juce::MidiMessage (e.bytes, e.size);
        auto beat = juce::jmax (clipStart, song.secondsToBeat (juce::jmax (0.0, e.seconds - latency)));

        if (message.isNoteOn())
        {
            closeNote (message.getNoteNumber(), beat);   // note rejouée sans relâchement
            noteStart[message.getNoteNumber()] = beat;
            noteVelocity[message.getNoteNumber()] = juce::jlimit (1, 127, (int) message.getVelocity());
        }
        else if (message.isNoteOff())
        {
            closeNote (message.getNoteNumber(), beat);
        }
        else if (message.isController())
        {
            content.controls.push_back ({ beat - clipStart, message.getControllerNumber(), message.getControllerValue() });
        }
        else if (message.isProgramChange())
        {
            content.controls.push_back ({ beat - clipStart, midi::programChange, message.getProgramChangeNumber() });
        }
    }

    for (int pitch = 0; pitch < 128; ++pitch)
        closeNote (pitch, endBeat);   // notes encore tenues à l'arrêt

    if (content.notes.empty() && content.controls.empty())
        return;

    song.addMidiClip (take.trackId, clipStart, clipEnd - clipStart,
                      track.getName() + rc::tr (" (prise)"), content);
}

void ShowEngine::manageMacros()
{
    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        if (! node.isModule() || node.getModuleType() != modules::macro)
            continue;

        if (auto* macro = dynamic_cast<modules::MacroModule*> (getProcessor (node.getId())))
            if (macro->takeTriggers() > 0)
                runMacro (node.getId(), Source::midi);   // note, CC, PC sur son entrée, ou paramètre « Déclencher »
    }
}

bool ShowEngine::triggerMacrosForKey (const juce::KeyPress& key)
{
    juce::StringArray matching;

    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        auto description = node.state[ids::keyTrigger].toString();

        if (node.isModule() && node.getModuleType() == modules::macro && description.isNotEmpty()
             && juce::KeyPress::createFromDescription (description) == key)
            matching.add (node.getId());
    }

    for (auto& id : matching)
        runMacro (id, Source::keyboard);

    return ! matching.isEmpty();
}

void ShowEngine::runMacro (const juce::String& nodeId, Source source)
{
    auto node = show->getRackNodeById (nodeId);
    if (! node.isValid())
        return;

    // Copie des actions : une action peut modifier le modèle (bypass…)
    auto actions = node.state.createCopy();

    for (auto action : actions)
    {
        if (! action.hasType (ids::ACTION))
            continue;

        auto kind = action[ids::kind].toString();
        auto a = action[ids::argA], b = action[ids::argB], c = action[ids::argC], d = action[ids::argD];

        if (kind == macros::transport)
        {
            auto op = a.toString();
            if      (op == "play")          play();
            else if (op == "stop")          stop (source);
            else if (op == "playStop")      togglePlay (source);
            else if (op == "songStart")     setPositionInSong (currentSong(), 0.0);
            else if (op == "nextSong")      nextSong (source);
            else if (op == "previousSong")  previousSong();
            else if (op == "nextPart")      nextPart (source);
            else if (op == "previousPart")  previousPart();
        }
        else if (kind == macros::part)
        {
            goToPart (juce::jmax (1, (int) a) - 1);
        }
        else if (kind == macros::entry)
        {
            goToSetlistEntry (juce::jmax (1, (int) a) - 1);
        }
        else if (kind == macros::snapshot)
        {
            if (auto index = show->indexOfSnapshot (a.toString()); index >= 0)
                recallSnapshot (index);
        }
        else if (kind == macros::midi)
        {
            auto* macro = dynamic_cast<modules::MacroModule*> (getProcessor (nodeId));
            if (macro == nullptr)
                continue;

            auto type = a.toString();
            auto channel = juce::jlimit (1, 16, (int) b);
            auto number = juce::jlimit (0, 127, (int) c);
            auto value = juce::jlimit (0, 127, (int) d);

            if (type == "pc")
            {
                macro->sendMidi (juce::MidiMessage::programChange (channel, number));
            }
            else if (type == "cc")
            {
                macro->sendMidi (juce::MidiMessage::controllerEvent (channel, number, value));
            }
            else
            {
                // Note : relâchée 200 ms plus tard
                macro->sendMidi (juce::MidiMessage::noteOn (channel, number, (juce::uint8) juce::jmax (1, value)));

                juce::Timer::callAfterDelay (200, [this, nodeId, channel, number]
                {
                    if (auto* m = dynamic_cast<modules::MacroModule*> (getProcessor (nodeId)))
                        m->sendMidi (juce::MidiMessage::noteOff (channel, number));
                });
            }
        }
        else if (kind == macros::bypass)
        {
            if (auto target = show->getRackNodeById (a.toString()); target.isValid() && target.isPlugin())
            {
                auto mode = b.toString();
                target.setBypassed (mode == "on" ? true : mode == "off" ? false : ! target.isBypassed());
            }
        }
        else if (kind == macros::click)
        {
            auto mode = a.toString();
            setClickEnabled (mode == "on" ? true : mode == "off" ? false : ! isClickEnabled());
        }
        else if (kind == macros::panic)
        {
            panic();
        }
        else if (kind == macros::param)
        {
            if (auto* parameter = findParameter (a.toString(), b.toString()))
                parameter->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (float) c));
        }
    }
}

void ShowEngine::manageRecorderModules()
{
    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        if (! node.isModule() || node.getModuleType() != modules::recorder)
            continue;

        auto id = node.getId();
        auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (id));
        if (recorder == nullptr)
            continue;

        auto wanted = recorder->isRecordRequested();
        auto it = recorderSessions.find (id);

        // Un ancien enregistrement chargé pour être relu : on n'y écrit jamais, une nouvelle session commence.
        if (wanted && it != recorderSessions.end() && it->second->loaded)
        {
            stopRecorderSession (id);
            it = recorderSessions.end();
        }

        if (wanted && it == recorderSessions.end())
        {
            // Nouvelle session : un dossier, un fichier par entrée
            auto* device = audio.getDeviceManager().getCurrentAudioDevice();
            if (device == nullptr)
                continue;

            // Dossier : le nom choisi dans la fenêtre (doublon : _002, _003…), sinon nom + date
            auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
            auto chosen = node.state[ids::recorderName].toString().trim();
            auto session = std::make_unique<RecorderSession>();
            session->folder = uniqueRecordingFolder (chosen.isNotEmpty() ? chosen : node.getName() + " " + stamp);
            session->sampleRate = device->getCurrentSampleRate();
            session->channels = recorder->isStereo() ? 2 : 1;
            session->names = recorderTrackNames (node, recorder->getNumInputs());

            for (int k = 0; k < recorder->getNumInputs(); ++k)
            {
                auto label = juce::String (k + 1).paddedLeft ('0', 2) + " " + session->names[k];
                session->files.push_back (session->folder.getChildFile (juce::File::createLegalFileName (label) + ".wav"));
                session->frames.push_back (0);
            }

            // Une piste MIDI (un fichier .mid) par entrée MIDI, numérotées après les pistes audio
            for (int k = 0; k < recorder->getNumMidiInputs(); ++k)
            {
                auto name = "MIDI " + juce::String (k + 1);
                auto label = juce::String (recorder->getNumInputs() + k + 1).paddedLeft ('0', 2) + " " + name;
                session->midiNames.add (name);
                session->midiFiles.push_back (session->folder.getChildFile (juce::File::createLegalFileName (label) + ".mid"));
                session->midiEvents.emplace_back();
            }

            it = recorderSessions.emplace (id, std::move (session)).first;
        }

        if (it == recorderSessions.end())
            continue;

        auto& session = *it->second;

        if (wanted && ! session.recording)
        {
            // (Re)prise : les fichiers de la session s'allongent
            recorder->stopReplay();
            std::vector<recording::TakeWriter*> pointers;

            if (! session.files.empty())
                session.folder.createDirectory();

            for (size_t k = 0; k < session.files.size(); ++k)
            {
                auto writer = std::make_unique<recording::TakeWriter> (recordThread);
                if (! writer->open (session.files[k], session.sampleRate, session.channels, 10.0, true))
                    break;

                pointers.push_back (writer.get());
                session.writers.push_back (std::move (writer));
            }

            // Le MIDI reprend à la fin actuelle de la session (alignée sur l'audio)
            recorder->setTakes (pointers, ! session.midiFiles.empty(), session.getLength());
            session.recording = true;
        }
        else if (! wanted && session.recording)
        {
            pauseRecorderSession (session, *recorder);   // fichiers complets sur le disque, relisibles
        }
        else if (session.recording)
        {
            collectRecorderMidi (session, *recorder);    // vide la file régulièrement
        }
    }

    // Enregistreurs disparus du rack
    for (auto it = recorderSessions.begin(); it != recorderSessions.end();)
    {
        auto id = (it++)->first;
        if (! show->getRackNodeById (id).isValid())
            stopRecorderSession (id);
    }
}

juce::StringArray ShowEngine::recorderTrackNames (const RackNode& node, int numInputs) const
{
    juce::StringArray names;

    for (int k = 0; k < numInputs; ++k)
    {
        auto custom = node.getPinName (true, juce::String (k));
        names.add (custom.isNotEmpty() ? custom : rc::tr ("Entrée ") + juce::String (k + 1));
    }

    return names;
}

void ShowEngine::pauseRecorderSession (RecorderSession& session, modules::RecorderModule& recorder)
{
    auto midiEnd = recorder.getMidiRecordPosition();
    recorder.setTakes ({});   // le thread audio lâche les fichiers

    for (size_t k = 0; k < session.writers.size() && k < session.frames.size(); ++k)
    {
        session.writers[k]->close();
        session.frames[k] = session.writers[k]->getFramesBefore() + session.writers[k]->getNumSamples();
    }

    session.writers.clear();

    // Pistes MIDI : les derniers messages, puis les fichiers .mid réécrits en entier
    if (! session.midiFiles.empty())
    {
        collectRecorderMidi (session, recorder);
        session.midiFrames = juce::jmax (session.midiFrames, midiEnd);
        session.folder.createDirectory();

        for (size_t k = 0; k < session.midiFiles.size(); ++k)
            writeMidiFile (session.midiFiles[k], session.midiEvents[k], session.getLength(), session.sampleRate);
    }

    session.recording = false;
}

void ShowEngine::collectRecorderMidi (RecorderSession& session, modules::RecorderModule& recorder)
{
    std::vector<recording::MidiEventAt> received;
    recorder.collectMidi (received);

    for (auto& e : received)
        if (juce::isPositiveAndBelow (e.track, (int) session.midiEvents.size()))
            session.midiEvents[(size_t) e.track].push_back (e);
}

void ShowEngine::writeMidiFile (const juce::File& file, const std::vector<recording::MidiEventAt>& events,
                                juce::int64 lengthFrames, double sampleRate)
{
    // 960 ticks par noire à 120 BPM : 1920 ticks par seconde, tempo écrit dans le fichier.
    constexpr double ticksPerSecond = 1920.0;
    auto toTicks = [sampleRate] (juce::int64 frame) { return (double) frame / juce::jmax (1.0, sampleRate) * ticksPerSecond; };

    juce::MidiMessageSequence sequence;
    sequence.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0.0);

    for (auto& e : events)
        sequence.addEvent (juce::MidiMessage (e.bytes, e.size), toTicks (e.frame));

    auto end = juce::MidiMessage::endOfTrack();
    end.setTimeStamp (juce::jmax (toTicks (lengthFrames), sequence.getEndTime()));
    sequence.addEvent (end);
    sequence.updateMatchedPairs();

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote (960);
    midiFile.addTrack (sequence);

    file.deleteFile();
    juce::FileOutputStream out (file);

    if (out.openedOk())
        midiFile.writeTo (out);
}

bool ShowEngine::readMidiFile (const juce::File& file, double sampleRate, std::vector<recording::MidiEventAt>& events,
                               juce::int64& lengthFrames)
{
    juce::FileInputStream in (file);
    juce::MidiFile midiFile;

    if (! in.openedOk() || ! midiFile.readFrom (in))
        return false;

    midiFile.convertTimestampTicksToSeconds();
    lengthFrames = (juce::int64) (midiFile.getLastTimestamp() * sampleRate);

    for (int t = 0; t < midiFile.getNumTracks(); ++t)
        for (auto* holder : *midiFile.getTrack (t))
        {
            auto& message = holder->message;
            if (message.isMetaEvent() || message.isSysEx() || message.getRawDataSize() > 3)
                continue;

            recording::MidiEventAt e;
            e.frame = (juce::int64) (message.getTimeStamp() * sampleRate);
            e.size = message.getRawDataSize();
            std::memcpy (e.bytes, message.getRawData(), (size_t) e.size);
            events.push_back (e);
        }

    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.frame < b.frame; });
    return true;
}

void ShowEngine::stopRecorderSession (const juce::String& nodeId)
{
    auto it = recorderSessions.find (nodeId);
    if (it == recorderSessions.end())
        return;

    auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (nodeId));

    if (recorder != nullptr)
    {
        if (it->second->recording)
            pauseRecorderSession (*it->second, *recorder);   // fichiers .mid écrits

        recorder->stopReplay();
        recorder->setTakes ({});
        recorder->setReplayPosition (0);
    }

    for (auto& writer : it->second->writers)
        writer->close();

    recorderSessions.erase (it);
}

ShowEngine::RecorderStatus ShowEngine::getRecorderStatus (const juce::String& nodeId)
{
    RecorderStatus status;
    auto node = show->getRackNodeById (nodeId);
    auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (nodeId));

    if (! node.isValid() || recorder == nullptr)
        return status;

    status.replaying = recorder->isReplaying();
    auto it = recorderSessions.find (nodeId);

    if (it == recorderSessions.end())
    {
        status.names = recorderTrackNames (node, recorder->getNumInputs());
        status.numAudioTracks = status.names.size();

        for (int k = 0; k < recorder->getNumMidiInputs(); ++k)
        {
            status.names.add ("MIDI " + juce::String (k + 1));
            status.midiNotes.emplace_back();
        }

        status.seconds.resize ((size_t) status.names.size(), 0.0);
        return status;
    }

    auto& session = *it->second;

    if (session.recording)
        collectRecorderMidi (session, *recorder);   // les notes apparaissent pendant l'enregistrement

    status.hasSession = true;
    status.loaded = session.loaded;
    status.recording = session.recording;
    status.folder = session.folder;
    status.files = session.files;
    status.names = session.names;
    status.sampleRate = session.sampleRate;
    status.numAudioTracks = (int) session.files.size();

    for (size_t k = 0; k < session.files.size(); ++k)
    {
        auto frames = session.frames[k];

        if (session.recording && k < session.writers.size())
            frames = session.writers[k]->getFramesBefore() + session.writers[k]->getNumSamples();

        status.seconds.push_back ((double) frames / session.sampleRate);
        status.lengthSeconds = juce::jmax (status.lengthSeconds, status.seconds.back());
    }

    auto midiFrames = session.recording ? juce::jmax (session.midiFrames, recorder->getMidiRecordPosition()) : session.midiFrames;

    for (size_t k = 0; k < session.midiFiles.size(); ++k)
    {
        status.files.push_back (session.midiFiles[k]);
        status.names.add (session.midiNames[(int) k]);
        status.seconds.push_back ((double) midiFrames / session.sampleRate);
        status.lengthSeconds = juce::jmax (status.lengthSeconds, status.seconds.back());

        std::vector<double> notes;
        for (auto& e : session.midiEvents[k])
            if ((e.bytes[0] & 0xf0) == 0x90 && e.size == 3 && e.bytes[2] > 0)
                notes.push_back ((double) e.frame / session.sampleRate);

        status.midiNotes.push_back (std::move (notes));
    }

    status.positionSeconds = (double) recorder->getReplayPosition() / session.sampleRate;
    return status;
}

bool ShowEngine::setRecorderReplay (const juce::String& nodeId, bool shouldPlay)
{
    auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (nodeId));
    auto it = recorderSessions.find (nodeId);

    if (recorder == nullptr)
        return false;

    if (! shouldPlay)
    {
        recorder->stopReplay();
        return true;
    }

    // Jamais en même temps que le projet, ni pendant l'enregistrement
    if (isPlaying() || it == recorderSessions.end() || it->second->recording)
        return false;

    auto& session = *it->second;
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
    juce::int64 length = 0;

    for (size_t k = 0; k < session.files.size(); ++k)
    {
        std::unique_ptr<juce::AudioFormatReader> reader;

        if (session.frames[k] > 0)
            if (auto* source = formatManager.createReaderFor (session.files[k]))
            {
                // Lecture anticipée sur le thread disque : le thread audio n'attend jamais.
                auto buffered = std::make_unique<juce::BufferingAudioReader> (source, audio.getDiskThread(),
                                                                              (int) (session.sampleRate * 4.0));
                buffered->setReadTimeout (0);
                length = juce::jmax (length, buffered->lengthInSamples);
                reader = std::move (buffered);
            }

        readers.push_back (std::move (reader));
    }

    // Pistes MIDI : rejouées sur les sorties MIDI du module (piste k -> sortie k)
    std::vector<modules::RecorderModule::MidiTrack> midiTracks;

    for (auto& events : session.midiEvents)
    {
        midiTracks.push_back (events);
        std::stable_sort (midiTracks.back().begin(), midiTracks.back().end(),
                          [] (const auto& a, const auto& b) { return a.frame < b.frame; });
    }

    if (! session.midiFiles.empty())
        length = juce::jmax (length, session.midiFrames);

    if (length <= 0)
        return false;

    recorder->startReplay (std::move (readers), std::move (midiTracks), length);
    return true;
}

void ShowEngine::seekRecorder (const juce::String& nodeId, double seconds)
{
    auto it = recorderSessions.find (nodeId);

    if (auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (nodeId)))
        recorder->setReplayPosition ((juce::int64) (seconds * (it != recorderSessions.end() ? it->second->sampleRate : 48000.0)));
}

juce::File ShowEngine::uniqueRecordingFolder (const juce::String& wantedName) const
{
    auto parent = getRecordingFolder();
    auto base = juce::File::createLegalFileName (wantedName.trim());

    if (base.isEmpty())
        base = "Enregistrement";

    auto candidate = parent.getChildFile (base);

    // Doublon : nom_002, nom_003…
    for (int n = 2; candidate.exists() && n < 10000; ++n)
        candidate = parent.getChildFile (base + "_" + juce::String (n).paddedLeft ('0', 3));

    return candidate;
}

void ShowEngine::closeRecorder (const juce::String& nodeId, const juce::String& folderName)
{
    // L'enregistrement s'arrête, la session se termine : le suivant repartira de zéro.
    if (auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (nodeId)))
        recorder->getRecordParameter().setValueNotifyingHost (0.0f);

    auto it = recorderSessions.find (nodeId);
    juce::File folder;
    auto wasRecorded = false;

    if (it != recorderSessions.end())
    {
        folder = it->second->folder;
        wasRecorded = ! it->second->loaded;
    }

    stopRecorderSession (nodeId);   // fichiers fermés, complets sur le disque

    // Nom donné au moment de fermer : le dossier enregistré est renommé (doublon : _002…)
    auto name = juce::File::createLegalFileName (folderName.trim());

    if (wasRecorded && name.isNotEmpty() && folder.isDirectory() && folder.getFileName() != name
         && ! folder.getFileName().startsWith (name + "_"))
        folder.moveFileTo (uniqueRecordingFolder (name));
}

juce::Array<juce::File> ShowEngine::getRecorderFolders() const
{
    // Les dossiers de sessions : sous-dossiers du dossier des enregistrements qui contiennent des WAV ou des .mid
    juce::Array<juce::File> folders;

    for (const auto& entry : juce::RangedDirectoryIterator (getRecordingFolder(), false, "*", juce::File::findDirectories))
        if (! entry.getFile().findChildFiles (juce::File::findFiles, false, "*.wav;*.mid").isEmpty())
            folders.add (entry.getFile());

    // Les plus récents d'abord
    std::sort (folders.begin(), folders.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getLastModificationTime() > b.getLastModificationTime(); });
    return folders;
}

bool ShowEngine::loadRecorderFolder (const juce::String& nodeId, const juce::File& folder)
{
    auto* recorder = dynamic_cast<modules::RecorderModule*> (getProcessor (nodeId));
    if (recorder == nullptr || recorder->isRecordRequested())
        return false;   // jamais pendant un enregistrement

    auto wavs = folder.findChildFiles (juce::File::findFiles, false, "*.wav");
    auto mids = folder.findChildFiles (juce::File::findFiles, false, "*.mid");
    wavs.sort();
    mids.sort();

    if (wavs.isEmpty() && mids.isEmpty())
        return false;

    stopRecorderSession (nodeId);

    auto session = std::make_unique<RecorderSession>();
    session->folder = folder;
    session->loaded = true;

    if (auto* device = audio.getDeviceManager().getCurrentAudioDevice())
        session->sampleRate = device->getCurrentSampleRate();   // session sans audio : celle de l'interface

    // « 01 Guitare.wav » -> « Guitare »
    auto trackName = [] (const juce::File& file)
    {
        auto name = file.getFileNameWithoutExtension();
        if (name.length() > 3 && juce::CharacterFunctions::isDigit (name[0]) && juce::CharacterFunctions::isDigit (name[1]) && name[2] == ' ')
            name = name.substring (3);
        return name;
    };

    for (auto& file : wavs)
    {
        if ((int) session->files.size() >= modules::RecorderModule::maxInputs)
            break;

        std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
        if (reader == nullptr)
            continue;

        if (session->files.empty())
            session->sampleRate = reader->sampleRate;

        session->files.push_back (file);
        session->frames.push_back (reader->lengthInSamples);
        session->names.add (trackName (file));
    }

    for (auto& file : mids)
    {
        if ((int) session->midiFiles.size() >= modules::RecorderModule::maxMidiInputs)
            break;

        std::vector<recording::MidiEventAt> events;
        juce::int64 length = 0;

        if (! readMidiFile (file, session->sampleRate, events, length))
            continue;

        session->midiFiles.push_back (file);
        session->midiNames.add (trackName (file));
        session->midiEvents.push_back (std::move (events));
        session->midiFrames = juce::jmax (session->midiFrames, length);
    }

    if (session->files.empty() && session->midiFiles.empty())
        return false;

    recorder->setReplayPosition (0);
    recorderSessions[nodeId] = std::move (session);
    return true;
}

void ShowEngine::stopAllRecording (bool commitToShow)
{
    finishTakes (commitToShow);

    while (! recorderSessions.empty())
        stopRecorderSession (recorderSessions.begin()->first);
}

void ShowEngine::compileAutomation (playback::CompiledShow& result)
{
    // Indices des paramètres par node, calculés une fois par compilation
    std::map<juce::String, std::map<juce::String, int>> paramIndices;
    std::map<juce::String, size_t> nodeEntry;

    auto indexOf = [this, &paramIndices] (const juce::String& nodeId, const juce::String& paramId)
    {
        auto it = paramIndices.find (nodeId);

        if (it == paramIndices.end())
        {
            std::map<juce::String, int> byId;
            auto params = getParameters (nodeId);

            for (int i = 0; i < params.size(); ++i)
                byId[getParameterId (*params[i])] = i;

            it = paramIndices.emplace (nodeId, std::move (byId)).first;
        }

        auto found = it->second.find (paramId);
        return found != it->second.end() ? found->second : -1;
    };

    auto numSongs = (size_t) show->getNumSongs();

    for (int songIndex = 0; songIndex < show->getNumSongs(); ++songIndex)
    {
        auto song = show->getSong (songIndex);
        auto& tempo = result.songs[(size_t) songIndex].tempo;

        for (int l = 0; l < song.getNumAutomationLanes(); ++l)
        {
            auto lane = song.getAutomationLane (l);
            if (! lane.isEnabled())
                continue;

            auto paramIndex = indexOf (lane.getNodeId(), lane.getParamId());
            auto points = lane.getPoints();

            if (paramIndex < 0 || points.empty())
                continue;   // node ou paramètre introuvable (plugin manquant…) : ignoré

            auto entry = nodeEntry.find (lane.getNodeId());
            if (entry == nodeEntry.end())
            {
                playback::CompiledShow::AutomationNode node;
                node.nodeId = lane.getNodeId();
                node.lanesBySong.resize (numSongs);
                result.automation.push_back (std::move (node));
                entry = nodeEntry.emplace (lane.getNodeId(), result.automation.size() - 1).first;
            }

            playback::CompiledShow::AutomationLane compiledLane;
            compiledLane.paramIndex = paramIndex;

            for (auto& point : points)
                compiledLane.points.push_back ({ musical::beatToSeconds (tempo, point.beat), point.value });

            result.automation[entry->second].lanesBySong[(size_t) songIndex].push_back (std::move (compiledLane));
        }
    }
}

void ShowEngine::sendMidiPreview (const juce::String& trackId, const juce::MidiMessage& message)
{
    if (auto* node = dynamic_cast<nodes::MidiTrackNode*> (getProcessor (rack::trackNodeId (trackId))))
        node->sendPreview (message);
}

std::shared_ptr<playback::EventStream> ShowEngine::getStream (const AudioEvent& event,
                                                             const std::vector<double>& jumpPoints)
{
    auto file = event.getFile();
    if (! file.existsAsFile())
        return {};

    // Même événement, même fichier, même début, mêmes points de saut : on garde le lecteur.
    auto key = event.getId() + "|" + file.getFullPathName() + "|" + juce::String (event.getOffset(), 6);

    for (auto point : jumpPoints)
        key << "|" << juce::String (point, 4);
    usedStreamKeys.insert (key);

    if (auto it = streams.find (key); it != streams.end())
        return it->second;

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return {};

    auto offsetSamples = (juce::int64) (event.getOffset() * reader->sampleRate);
    auto stream = std::make_shared<playback::EventStream> (std::move (reader), offsetSamples,
                                                           audio.getDiskThread(), streamBufferSeconds,
                                                           jumpPoints, preloadSeconds);
    streams[key] = stream;
    return stream;
}

std::shared_ptr<const playback::ClickSample> ShowEngine::getClickSample (const juce::String& path, bool accent)
{
    auto key = path.isNotEmpty() ? path : juce::String (accent ? "<accent>" : "<temps>");

    if (auto it = clickSamples.find (key); it != clickSamples.end())
        return it->second;

    auto sample = std::make_shared<playback::ClickSample>();
    bool loaded = false;

    if (path.isNotEmpty())
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (juce::File (path)));

        if (reader != nullptr && reader->sampleRate > 0.0 && reader->lengthInSamples > 0)
        {
            // Mono, 5 secondes au plus, chargé en mémoire.
            auto length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 5.0));
            juce::AudioBuffer<float> temp (2, length);
            reader->read (&temp, 0, length, 0, true, true);

            sample->buffer.setSize (1, length);
            sample->buffer.copyFrom (0, 0, temp, 0, 0, length);

            if (reader->numChannels > 1)
            {
                sample->buffer.addFrom (0, 0, temp, 1, 0, length);
                sample->buffer.applyGain (0.5f);
            }

            sample->sampleRate = reader->sampleRate;
            loaded = true;
        }
    }

    if (! loaded)
    {
        // Son par défaut : courte sinusoïde amortie, plus aiguë sur le temps fort.
        constexpr double rate = 48000.0;
        auto length = (int) (rate * 0.04);
        auto frequency = accent ? 1600.0 : 1000.0;
        auto level = accent ? 0.9f : 0.6f;

        sample->buffer.setSize (1, length);
        for (int i = 0; i < length; ++i)
        {
            auto t = i / rate;
            sample->buffer.setSample (0, i, level * (float) (std::sin (juce::MathConstants<double>::twoPi * frequency * t)
                                                               * std::exp (-t / 0.008)));
        }

        sample->sampleRate = rate;
    }

    clickSamples[key] = sample;
    return sample;
}

void ShowEngine::releaseRetired (bool all)
{
    auto now = juce::Time::getMillisecondCounter();

    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [&] (const Retired& r) { return all || now - r.time > retireDelayMs; }),
                   retired.end());
}

//==============================================================================
// Graphe
//==============================================================================
void ShowEngine::syncMidiPorts()
{
    // Appareils MIDI actifs en ce moment : entrées activées (onglet Audio / MIDI), sorties cochées
    juce::StringArray inputsOn, outputsOn = audio.getEnabledMidiOutputs();
    auto& devices = audio.getDeviceManager();

    for (auto& device : juce::MidiInput::getAvailableDevices())
        if (devices.isMidiInputDeviceEnabled (device.identifier))
            inputsOn.addIfNotAlreadyThere (device.name);

    // Liste du show : un nouvel appareil prend la place suivante ; un appareil absent garde la
    // sienne (sa broche est masquée, ses câbles restent).
    auto extend = [] (RackNode node, const juce::StringArray& active)
    {
        if (! node.isValid())
            return juce::StringArray();

        auto ports = node.getMidiPorts();
        auto before = ports.size();

        for (auto& name : active)
            if (ports.size() < ShowGraph::maxMidiPorts)
                ports.addIfNotAlreadyThere (name);

        if (ports.size() != before)
            node.setMidiPorts (ports);

        return ports;
    };

    auto inputPorts = extend (show->getRackNodeById (rack::midiIn), inputsOn);
    auto outputPorts = extend (show->getRackNodeById (rack::midiOut), outputsOn);

    juce::Array<bool> inputActive;
    for (auto& name : inputPorts)
        inputActive.add (inputsOn.contains (name));

    std::vector<juce::MidiOutput*> outputDevices;
    for (auto& name : outputPorts)
        outputDevices.push_back (outputsOn.contains (name) ? audio.getOpenMidiOutput (name) : nullptr);

    audio.getGraph().setMidiInputPorts (inputPorts, inputActive);
    audio.getGraph().setMidiOutputPorts (outputPorts, outputDevices);
}

void ShowEngine::syncRack()
{
    auto& graph = audio.getGraph();
    updateConsoleChannelMap();
    syncMidiPorts();

    // --- 1. Nodes -------------------------------------------------------------------
    std::set<juce::String> wanted;
    auto snapshotsWereDirty = snapshotsDirty;

    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        auto id = node.getId();
        wanted.insert (id);

        // Module reconfiguré (nombre d'entrées / sorties, mono / stéréo), node mise en arrêt
        // forcé ou réactivée : on la recrée, en conservant ses réglages.
        auto signature = node.isModule() ? node.getModuleType() + "|" + juce::String (node.getModuleInputs())
                                             + "|" + juce::String (node.getModuleOutputs())
                                             + "|" + (node.isModuleStereo() ? "s" : "m")
                                             + "|" + juce::String (node.getModuleMidiInputs())
                                         : juce::String();

        if (node.isRemovable() && node.isForcedStop() && ! modules::isHardwareModule (node.getModuleType()))
            signature << "|stop";

        // Module hardware : recréé quand ses ports changent, ou (MIDI) quand un port apparaît / change de place
        if (node.isModule() && modules::isHardwareModule (node.getModuleType()))
        {
            signature << "|" << node.getHardwarePorts().joinIntoString ("\n");

            if (modules::isHardwareMidi (node.getModuleType()))
                for (auto index : resolveHardwarePorts (node))
                    signature << "|" << index;
        }

        if (graphNodes.count (id) > 0 && graphSignatures[id] != signature)
        {
            capturePluginState (id);
            rebuildMidiMappings (nullptr, &id);   // plus d'assignation MIDI vers l'ancien module
            removeGraphNode (id);
        }

        graphSignatures[id] = signature;

        if (graphNodes.count (id) > 0 || nodeErrors.count (id) > 0)
            continue;   // déjà dans le graphe, ou échec déjà signalé (pas de nouvel essai à chaque synchro)

        auto processor = createProcessor (node);
        if (processor == nullptr)
            continue;

        auto* raw = processor.get();

        if (auto added = graph.addNode (std::move (processor)))
        {
            graphNodes[id] = added->nodeID;
            snapshotsDirty = true;   // nouveaux paramètres

            // Broches mémorisées : pour dessiner un plugin introuvable, et pour la remplaçante
            // d'une node en arrêt forcé.
            if (node.isRemovable() && dynamic_cast<nodes::StoppedNode*> (raw) == nullptr)
                node.storePins ({ raw->getTotalNumInputChannels(), raw->getTotalNumOutputChannels(),
                                  raw->acceptsMidi(), raw->producesMidi() });
        }
    }

    // Avant de retirer des nodes : plus aucune assignation MIDI ne doit pointer sur elles.
    rebuildMidiMappings (&wanted);

    for (auto it = graphNodes.begin(); it != graphNodes.end();)
    {
        auto id = (it++)->first;
        if (wanted.count (id) == 0)
            removeGraphNode (id);
    }

    for (auto it = nodeErrors.begin(); it != nodeErrors.end();)
        it = wanted.count (it->first) > 0 ? std::next (it) : nodeErrors.erase (it);

    for (auto it = graphSignatures.begin(); it != graphSignatures.end();)
        it = wanted.count (it->first) > 0 ? std::next (it) : graphSignatures.erase (it);

    syncNodeParameters();

    // --- 2. Connexions ----------------------------------------------------------------
    using Connection = juce::AudioProcessorGraph::Connection;

    auto toGraphChannel = [] (int channel)
    {
        return channel == rack::midiChannel ? juce::AudioProcessorGraph::midiChannelIndex : channel;
    };

    std::vector<Connection> wantedConnections;
    std::set<juce::String> wantedTaps;
    auto midiIndex = juce::AudioProcessorGraph::midiChannelIndex;

    for (int i = 0; i < show->getNumConnections(); ++i)
    {
        auto c = show->getConnection (i);
        auto source = graphNodes.find (c.getSourceNode());
        auto dest   = graphNodes.find (c.getDestNode());

        if (source == graphNodes.end() || dest == graphNodes.end())
            continue;

        juce::AudioProcessorGraph::NodeAndChannel from { source->second, toGraphChannel (c.getSourceChannel()) };
        juce::AudioProcessorGraph::NodeAndChannel to   { dest->second,   toGraphChannel (c.getDestChannel()) };

        // Sortie MIDI en plus : par une prise invisible, exécutée juste après le module.
        if (c.getSourceChannel() < rack::midiChannel)
        {
            auto* multi = dynamic_cast<modules::MultiMidiOutput*> (getProcessor (c.getSourceNode()));
            auto extra = c.getExtraMidiOutput();

            if (multi == nullptr || ! juce::isPositiveAndBelow (extra, multi->getNumExtraMidiOutputs()))
                continue;

            auto key = c.getSourceNode() + "#" + juce::String (extra);
            wantedTaps.insert (key);

            if (tapNodes.count (key) == 0)
                if (auto added = graph.addNode (std::make_unique<modules::MidiTapNode> (*multi, extra)))
                    tapNodes[key] = added->nodeID;

            auto tap = tapNodes.find (key);
            if (tap == tapNodes.end())
                continue;

            wantedConnections.push_back ({ { source->second, midiIndex }, { tap->second, midiIndex } });   // ordre d'exécution
            from = { tap->second, midiIndex };
        }

        // Entrée MIDI en plus : par une prise invisible, exécutée juste avant le module.
        if (c.getDestChannel() < rack::midiChannel)
        {
            auto* multi = dynamic_cast<modules::MultiMidiInput*> (getProcessor (c.getDestNode()));
            auto extra = rack::midiChannel - c.getDestChannel() - 1;

            if (multi == nullptr || ! juce::isPositiveAndBelow (extra, multi->getNumExtraMidiInputs()))
                continue;

            auto key = c.getDestNode() + "#in" + juce::String (extra);
            wantedTaps.insert (key);

            if (tapNodes.count (key) == 0)
                if (auto added = graph.addNode (std::make_unique<modules::MidiInputTapNode> (*multi, extra)))
                    tapNodes[key] = added->nodeID;

            auto tap = tapNodes.find (key);
            if (tap == tapNodes.end())
                continue;

            wantedConnections.push_back ({ { tap->second, midiIndex }, { dest->second, midiIndex } });     // ordre d'exécution
            to = { tap->second, midiIndex };
        }

        wantedConnections.push_back ({ from, to });
    }

    // Modules hardware audio : câbles cachés vers / depuis les nodes fixes Entrées / Sorties audio
    // (canal choisi <-> broche k ; un même canal peut servir plusieurs fois).
    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        auto moduleType = node.getModuleType();

        if (! node.isModule() || (moduleType != modules::hwAudioIn && moduleType != modules::hwAudioOut))
            continue;

        auto self = graphNodes.find (node.getId());
        auto input = moduleType == modules::hwAudioIn;
        auto io = graphNodes.find (input ? rack::audioIn : rack::audioOut);

        if (self == graphNodes.end() || io == graphNodes.end())
            continue;

        auto indices = resolveHardwarePorts (node);

        for (int k = 0; k < (int) indices.size(); ++k)
        {
            if (indices[(size_t) k] < 0)
                continue;   // canal désactivé ou absent : broche muette

            if (input)
                wantedConnections.push_back ({ { io->second, indices[(size_t) k] }, { self->second, k } });
            else
                wantedConnections.push_back ({ { self->second, k }, { io->second, indices[(size_t) k] } });
        }
    }

    // Prises qui ne servent plus
    for (auto it = tapNodes.begin(); it != tapNodes.end();)
    {
        if (wantedTaps.count (it->first) == 0)
        {
            graph.removeNode (it->second);
            it = tapNodes.erase (it);
        }
        else
        {
            ++it;
        }
    }

    for (auto& existing : graph.getConnections())
        if (std::find (wantedConnections.begin(), wantedConnections.end(), existing) == wantedConnections.end())
            graph.removeConnection (existing);

    // Une connexion vers un canal inexistant (sortie désactivée…) reste dans le modèle :
    // elle sera rétablie dès que le canal existera.
    for (auto& c : wantedConnections)
        if (! graph.isConnected (c) && graph.canConnect (c))
            graph.addConnection (c);

    rebuildMidiMappings();

    // Nodes créées hors compilation (module reconfiguré…) : les tables de snapshots,
    // qui dépendent de l'ordre de leurs paramètres, sont à refaire.
    if (! compiling && snapshotsDirty && ! snapshotsWereDirty)
    {
        needsCompile = true;
        triggerAsyncUpdate();
    }
}

//==============================================================================
// Paramètres
//==============================================================================
void ShowEngine::syncNodeParameters()
{
    // Modèle -> paramètres. N'écrit que ce qui diffère (pas de notification inutile).
    auto setFloat = [] (nodes::SyncedFloatParameter& p, double value)
    {
        if (std::abs (p.get() - (float) value) > 1.0e-4f)
            p.setValueNotifyingHost (p.convertTo0to1 ((float) value));
    };

    auto setBool = [] (nodes::SyncedBoolParameter& p, bool value)
    {
        if (p.get() != value)
            p.setValueNotifyingHost (value ? 1.0f : 0.0f);
    };

    auto click = show->getClick();

    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        auto* processor = getProcessor (node.getId());

        if (auto* track = dynamic_cast<nodes::TrackNode*> (processor))
        {
            auto model = show->getTrackById (node.getTrackId());
            setFloat (track->getVolume(), model.getVolumeDb());
            setBool (track->getMute(), model.isMuted());
        }
        else if (auto* midiTrack = dynamic_cast<nodes::MidiTrackNode*> (processor))
        {
            setBool (midiTrack->getMute(), show->getTrackById (node.getTrackId()).isMuted());
        }
        else if (auto* clickNode = dynamic_cast<nodes::ClickNode*> (processor))
        {
            setBool (clickNode->getEnabled(), click.isEnabled());
            setFloat (clickNode->getVolume(), click.getVolumeDb());
        }
        else if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (processor))
        {
            setBool (wrapper->getBypass(), node.isBypassed());
        }
        else if (auto* macroModule = dynamic_cast<modules::MacroModule*> (processor))
        {
            auto type = node.state[ids::midiTrigger].toString();
            auto trigger = type == "note" ? modules::MacroModule::MidiTrigger::note
                         : type == "cc"   ? modules::MacroModule::MidiTrigger::cc
                         : type == "pc"   ? modules::MacroModule::MidiTrigger::pc
                                          : modules::MacroModule::MidiTrigger::none;
            macroModule->setMidiTrigger (trigger, node.state[ids::triggerNumber], node.state[ids::triggerChannel]);
        }
        else if (auto* mixerModule = dynamic_cast<modules::MixerModule*> (processor))
        {
            // Noms donnés dans le rack, affichés par l'éditeur du Mixer
            juce::StringArray ins, outs;
            for (int k = 0; k < mixerModule->getNumInputs(); ++k)   ins.add (node.getPinName (true, juce::String (k)));
            for (int k = 0; k < mixerModule->getNumOutputs(); ++k)  outs.add (node.getPinName (false, juce::String (k)));
            mixerModule->setStripNames (ins, outs);
        }
        else if (auto* launcher = dynamic_cast<modules::SampleLauncherModule*> (processor))
        {
            syncSampleLauncher (node, *launcher);
        }
    }

    // Fichiers décodés qui ne servent plus à aucun Sample launcher : libérés
    for (auto it = decodedSamples.begin(); it != decodedSamples.end();)
        it = it->second.use_count() <= 1 ? decodedSamples.erase (it) : std::next (it);
}

void ShowEngine::syncSampleLauncher (const RackNode& node, modules::SampleLauncherModule& launcher)
{
    // Ne recharge que si la liste a changé (fichier, plage de vélocité, gain, décalage, enveloppe)
    juce::String signature;
    for (int i = 0; i < node.getNumSamples(); ++i)
    {
        auto slot = node.getSample (i);
        signature << slot.file.getFullPathName() << "|" << slot.velocityLow << "|" << slot.velocityHigh
                  << "|" << slot.gainDb << "|" << slot.offset << "|" << slot.state[ids::envelope].toString().replaceCharacter ('\n', ';')
                  << "|" << slot.file.getLastModificationTime().toMilliseconds() << "\n";
    }

    if (signature == launcher.loadedSignature)
        return;

    launcher.loadedSignature = signature;
    std::vector<modules::SampleLauncherModule::Layer> layers;

    for (int i = 0; i < node.getNumSamples(); ++i)
    {
        auto slot = node.getSample (i);
        auto key = slot.file.getFullPathName();
        std::shared_ptr<const modules::SampleAudio> audioData;

        if (auto it = decodedSamples.find (key); it != decodedSamples.end())
        {
            audioData = it->second;
        }
        else if (std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (slot.file)); reader != nullptr)
        {
            // Décodé une fois pour toutes en mémoire (10 minutes au plus)
            auto decoded = std::make_shared<modules::SampleAudio>();
            auto length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));
            auto channels = (int) juce::jlimit (1u, 2u, reader->numChannels);

            decoded->sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 48000.0;
            decoded->buffer.setSize (channels, juce::jmax (0, length));
            reader->read (&decoded->buffer, 0, juce::jmax (0, length), 0, true, channels > 1);

            audioData = decoded;
            decodedSamples[key] = audioData;
        }

        if (audioData == nullptr)
            continue;   // fichier absent ou illisible : la touche joue les autres

        modules::SampleLauncherModule::Layer layer;
        layer.audio = audioData;
        layer.velocityLow = juce::jmin (slot.velocityLow, slot.velocityHigh);
        layer.velocityHigh = juce::jmax (slot.velocityLow, slot.velocityHigh);
        layer.gain = dbToGain (slot.gainDb);
        layer.offsetSeconds = slot.offset;

        for (auto& point : slot.envelope)
            layer.envelope.push_back ({ point.beat * audioData->sampleRate, juce::jlimit (0.0f, 1.0f, point.value) });

        layers.push_back (std::move (layer));
    }

    launcher.setSamples (std::move (layers));
}

//==============================================================================
// Sample launcher : dossier des samples, import sans doublon
//==============================================================================
juce::File ShowEngine::getSamplesFolder() const
{
    if (app::samplesNextToProject() && showFile != juce::File())
        return showFile.getSiblingFile (showFile.getFileNameWithoutExtension() + " - Samples");

    return app::samplesFolder();
}

bool ShowEngine::isAudioFile (const juce::File& file)
{
    return file.existsAsFile() && formatManager.findFormatForFileExtension (file.getFileExtension()) != nullptr;
}

std::shared_ptr<const modules::SampleAudio> ShowEngine::getDecodedSample (const juce::File& file) const
{
    auto it = decodedSamples.find (file.getFullPathName());
    return it != decodedSamples.end() ? it->second : nullptr;
}

juce::File ShowEngine::importSample (const juce::File& source)
{
    return copyIntoFolder (source, getSamplesFolder());
}

juce::File ShowEngine::getMediaFolder (const juce::File& forShow)
{
    if (forShow == juce::File())
        return {};

    return forShow.getSiblingFile (forShow.getFileNameWithoutExtension() + juce::String::fromUTF8 (" - Médias"));
}

juce::File ShowEngine::importMedia (const juce::File& source)
{
    if (showFile == juce::File())
        return source;   // show jamais enregistré : la copie se fera au premier enregistrement

    auto copy = copyIntoFolder (source, getMediaFolder (showFile));
    return copy != juce::File() ? copy : source;
}

juce::File ShowEngine::copyIntoFolder (const juce::File& source, const juce::File& folder)
{
    if (! source.existsAsFile())
        return {};

    if (source.isAChildOf (folder))
        return source;   // déjà dans le dossier

    if (folder.createDirectory().failed())
        return {};

    auto sameContent = [&source] (const juce::File& other)
    {
        return other.getSize() == source.getSize() && juce::MD5 (other) == juce::MD5 (source);
    };

    auto base = juce::File::createLegalFileName (source.getFileNameWithoutExtension());
    auto extension = source.getFileExtension();

    // Le nom d'origine, puis nom_002, nom_003… : un fichier identique est réutilisé (pas de
    // doublon), un fichier différent de même nom donne une copie au nom suivant.
    for (int n = 1; n < 10000; ++n)
    {
        auto candidate = folder.getChildFile (n == 1 ? base + extension
                                                     : base + "_" + juce::String (n).paddedLeft ('0', 3) + extension);

        if (! candidate.exists())
            return source.copyFileTo (candidate) ? candidate : juce::File();

        if (candidate.existsAsFile() && sameContent (candidate))
            return candidate;
    }

    return {};
}

void ShowEngine::pullParametersToModel()
{
    // Paramètres modifiés par le MIDI -> modèle (sans historique d'annulation :
    // tourner un potard n'a pas à remplir Ctrl+Z).
    for (int i = 0; i < show->getNumRackNodes(); ++i)
    {
        auto node = show->getRackNode (i);
        auto* processor = getProcessor (node.getId());

        if (auto* track = dynamic_cast<nodes::TrackNode*> (processor))
        {
            if (track->getVolume().changed.exchange (false) | track->getMute().changed.exchange (false))
                if (auto model = show->getTrackById (node.getTrackId()); model.isValid())
                {
                    model.state.setProperty (ids::volumeDb, (double) track->getVolume().get(), nullptr);
                    model.state.setProperty (ids::mute, track->getMute().get(), nullptr);
                }
        }
        else if (auto* midiTrack = dynamic_cast<nodes::MidiTrackNode*> (processor))
        {
            if (midiTrack->getMute().changed.exchange (false))
                if (auto model = show->getTrackById (node.getTrackId()); model.isValid())
                    model.state.setProperty (ids::mute, midiTrack->getMute().get(), nullptr);
        }
        else if (auto* clickNode = dynamic_cast<nodes::ClickNode*> (processor))
        {
            if (clickNode->getEnabled().changed.exchange (false) | clickNode->getVolume().changed.exchange (false))
            {
                auto click = show->getClick();
                click.state.setProperty (ids::enabled, clickNode->getEnabled().get(), nullptr);
                click.state.setProperty (ids::volumeDb, (double) clickNode->getVolume().get(), nullptr);
            }
        }
        else if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (processor))
        {
            if (wrapper->getBypass().changed.exchange (false))
                node.state.setProperty (ids::bypassed, wrapper->getBypass().get(), nullptr);
        }
    }
}

void ShowEngine::buildSnapshotTables()
{
    snapshotsDirty = false;
    auto tables = std::make_shared<std::vector<playback::CompiledShow::SnapshotNode>>();
    auto numSnapshots = show->getNumSnapshots();

    for (int n = 0; n < show->getNumRackNodes(); ++n)
    {
        auto node = show->getRackNode (n);
        auto id = node.getId();

        if (node.isSnapshotExcluded())
            continue;

        // Paramètres de la node (dans l'ordre que les nodes utilisent) cochés pour les snapshots.
        std::map<juce::String, int> indexById;
        auto params = getParameters (id);

        for (int i = 0; i < params.size(); ++i)
        {
            auto paramId = getParameterId (*params[i]);
            if (node.isParameterInSnapshots (paramId))
                indexById[paramId] = i;
        }

        if (indexById.empty())
            continue;

        playback::CompiledShow::SnapshotNode entry;
        entry.nodeId = id;
        entry.valuesBySnapshot.resize ((size_t) numSnapshots);
        bool hasValues = false;

        for (int s = 0; s < numSnapshots; ++s)
        {
            auto stored = show->getSnapshot (s).state.getChildWithProperty (ids::nodeId, id);
            if (! stored.isValid())
                continue;

            juce::StringArray lines;
            lines.addLines (stored[ids::values].toString());

            for (auto& line : lines)
            {
                auto paramId = line.upToFirstOccurrenceOf ("\t", false, false);

                if (auto it = indexById.find (paramId); it != indexById.end())
                {
                    entry.valuesBySnapshot[(size_t) s].push_back ({ it->second,
                                                                    line.fromFirstOccurrenceOf ("\t", false, false).getFloatValue() });
                    hasValues = true;
                }
            }
        }

        if (hasValues)
            tables->push_back (std::move (entry));
    }

    snapshotTables = tables;
}

void ShowEngine::captureSnapshot (const Snapshot& snapshot)
{
    // Toutes les valeurs sont mémorisées, cochées ou non : la case « Snap. » agit au
    // rappel, et cocher un paramètre plus tard ne demande pas de recapturer.
    std::map<juce::String, juce::String> values;

    for (int n = 0; n < show->getNumRackNodes(); ++n)
    {
        auto node = show->getRackNode (n);
        auto id = node.getId();
        juce::String text;

        // Node en arrêt forcé : ses paramètres ne sont pas chargés, on garde ses valeurs mémorisées.
        if (node.isForcedStop())
        {
            if (auto stored = snapshot.state.getChildWithProperty (ids::nodeId, id); stored.isValid())
                values[id] = stored[ids::values].toString();
            continue;
        }

        for (auto* p : getParameters (id))
            text << getParameterId (*p) << "\t" << juce::String (p->getValue(), 6) << "\n";

        if (text.isNotEmpty())
            values[id] = text;
    }

    Snapshot (snapshot).setValues (values);
}

juce::Array<juce::AudioProcessorParameter*> ShowEngine::getParameters (const juce::String& nodeId)
{
    juce::Array<juce::AudioProcessorParameter*> result;
    auto* processor = getProcessor (nodeId);

    if (processor == nullptr)
        return result;

    for (auto* p : processor->getParameters())      // nodes internes, ou bypass de l'enveloppe
        result.add (p);

    if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (processor))
        for (auto* p : wrapper->getPlugin().getParameters())
            result.add (p);

    return result;
}

juce::String ShowEngine::getParameterDisplayName (const juce::String& nodeId, juce::AudioProcessorParameter& p)
{
    // Deux bypass coexistent pour un plugin : celui de Raclette (« Bypass », en tête)
    // et celui du plugin lui-même, renommé ici pour les distinguer.
    if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (getProcessor (nodeId)))
        if (&p == wrapper->getPlugin().getBypassParameter())
            return "Bypass (plugin)";

    return p.getName (64);
}

juce::String ShowEngine::getParameterId (juce::AudioProcessorParameter& p)
{
    if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (&p))
        return hosted->getParameterID();

    if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (&p))
        return withId->paramID;

    return "#" + juce::String (p.getParameterIndex());
}

juce::AudioProcessorParameter* ShowEngine::findParameter (const juce::String& nodeId, const juce::String& paramId)
{
    // Le bypass de l'enveloppe est cherché avant ceux du plugin : pas de confusion
    // possible avec un paramètre « bypass » du plugin lui-même.
    for (auto* p : getParameters (nodeId))
        if (getParameterId (*p) == paramId)
            return p;

    return nullptr;
}

juce::AudioProcessorParameter* ShowEngine::getLastTouchedParameter (const juce::String& nodeId)
{
    if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (getProcessor (nodeId)))
        return wrapper->getLastTouchedParameter();

    return nullptr;
}

void ShowEngine::rebuildMidiMappings (const std::set<juce::String>* onlyNodes, const juce::String* exceptNode)
{
    std::vector<MidiControl::Mapping> table;

    for (int i = 0; i < show->getNumMidiMappings(); ++i)
    {
        auto m = show->getMidiMapping (i);

        if ((onlyNodes != nullptr && onlyNodes->count (m.getNodeId()) == 0)
             || (exceptNode != nullptr && m.getNodeId() == *exceptNode))
            continue;

        if (auto* parameter = findParameter (m.getNodeId(), m.getParamId()))
            table.push_back ({ parameter, m.getDevice(), m.getChannel(), m.getCC(), m.getMin(), m.getMax(), m.isToggle() });
    }

    audio.getMidiControl().setMappings (std::move (table));

    // LFO : mêmes règles que les assignations MIDI (jamais de pointeur vers une node retirée)
    std::vector<ShowGraph::Lfo> lfos;

    for (int i = 0; i < show->getNumLfos(); ++i)
    {
        auto model = show->getLfo (i);

        ShowGraph::Lfo lfo;
        lfo.shape = (int) model.getShape();
        lfo.amplitude = model.getAmplitude();
        lfo.offset = model.getOffset();
        lfo.phaseOffset = model.getPhase();
        lfo.synced = model.isSynced();
        lfo.hz = model.getHz();
        lfo.cycleBeats = model.getCycleBeats();

        for (int t = 0; t < model.getNumTargets(); ++t)
        {
            auto target = model.getTarget (t);

            if ((onlyNodes != nullptr && onlyNodes->count (target.nodeId) == 0)
                 || (exceptNode != nullptr && target.nodeId == *exceptNode))
                continue;

            if (auto* parameter = findParameter (target.nodeId, target.paramId))
                lfo.targets.push_back ({ parameter, target.min, target.max });
        }

        lfos.push_back (std::move (lfo));   // une entrée par LFO, même sans cible (indices = ordre du modèle)
    }

    audio.getGraph().setLfos (std::move (lfos));
}

std::vector<int> ShowEngine::resolveHardwarePorts (const RackNode& node)
{
    auto type = node.getModuleType();
    juce::StringArray available;   // dans l'ordre des indices du graphe

    if (modules::isHardwareMidi (type))
    {
        available = show->getRackNodeById (type == modules::hwMidiIn ? rack::midiIn : rack::midiOut).getMidiPorts();
    }
    else if (auto* device = audio.getDeviceManager().getCurrentAudioDevice())
    {
        // Canaux du graphe = canaux actifs de l'interface, dans l'ordre
        auto input = type == modules::hwAudioIn;
        auto names = input ? device->getInputChannelNames() : device->getOutputChannelNames();
        auto active = input ? device->getActiveInputChannels() : device->getActiveOutputChannels();

        for (int i = 0; i < names.size(); ++i)
            if (active[i])
                available.add (names[i]);
    }

    std::vector<int> indices;
    for (auto& port : node.getHardwarePorts())
        indices.push_back (available.indexOf (port));

    return indices;
}

std::unique_ptr<juce::AudioProcessor> ShowEngine::createProcessor (const RackNode& node)
{
    using IO = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    auto type = node.getType();
    auto& graph = audio.getGraph();

    if (type == rack::audioIn)   return std::make_unique<IO> (IO::audioInputNode);
    if (type == rack::audioOut)  return std::make_unique<IO> (IO::audioOutputNode);
    if (type == rack::midiIn)    return metering::makeMetered<modules::MidiInputsNode> (graph);   // une broche par appareil
    if (type == rack::midiOut)   return std::make_unique<modules::MidiOutputsNode> (graph);
    if (type == rack::click)     return metering::makeMetered<nodes::ClickNode> (graph, node.getId());

    if (type == rack::console)
    {
        auto console = std::make_unique<modules::ConsoleModule> (graph, node.getId());

        juce::MemoryBlock data;
        if (node.getPluginState().isNotEmpty() && data.fromBase64Encoding (node.getPluginState()))
            console->setStateInformation (data.getData(), (int) data.getSize());

        return console;
    }
    if (type == rack::track)
    {
        if (show->getTrackById (node.getTrackId()).isMidi())
            return metering::makeMetered<nodes::MidiTrackNode> (graph, node.getId(), node.getTrackId());

        return metering::makeMetered<nodes::TrackNode> (graph, node.getId(), node.getTrackId());
    }

    // Modules hardware : rien à décharger, pas d'arrêt forcé (voir Engine/HardwareModules.h)
    if (node.isModule() && modules::isHardwareModule (node.getModuleType()))
    {
        auto moduleType = node.getModuleType();
        auto ports = node.getHardwarePorts();

        if (moduleType == modules::hwMidiIn)
            return metering::makeMetered<modules::HardwareMidiInputNode> (graph, node.getName(), ports, resolveHardwarePorts (node));

        if (moduleType == modules::hwMidiOut)
            return std::make_unique<modules::HardwareMidiOutputNode> (graph, node.getName(), ports, resolveHardwarePorts (node));

        if (moduleType == modules::hwAudioIn)
            return metering::makeMetered<modules::HardwareAudioNode> (node.getName(), ports.size());   // câbles animés

        return std::make_unique<modules::HardwareAudioNode> (node.getName(), ports.size());
    }

    // Arrêt forcé : le vrai plugin / module n'est pas chargé. Une remplaçante aux mêmes
    // broches laisse passer le signal ; ses réglages restent dans le modèle.
    if (node.isRemovable() && node.isForcedStop())
    {
        auto pins = node.getStoredPins();
        return std::make_unique<nodes::StoppedNode> (node.getName(), pins.numIns, pins.numOuts, pins.midiIn, pins.midiOut);
    }

    if (node.isModule())
    {
        auto module = modules::create (graph, node.getId(), node.getModuleType(),
                                       node.getModuleInputs(), node.getModuleOutputs(), node.isModuleStereo(),
                                       node.getModuleMidiInputs());

        juce::MemoryBlock data;
        if (module != nullptr && node.getPluginState().isNotEmpty() && data.fromBase64Encoding (node.getPluginState()))
            module->setStateInformation (data.getData(), (int) data.getSize());

        if (module == nullptr)
            nodeErrors[node.getId()] = rc::tr ("Module inconnu");

        return module;
    }

    if (! node.isPlugin())
        return {};

    juce::PluginDescription description;
    auto xml = juce::parseXML (node.getPluginDescription());

    if (xml == nullptr || ! description.loadFromXml (*xml))
    {
        nodeErrors[node.getId()] = rc::tr ("Description de plugin invalide");
        return {};
    }

    double sampleRate = 48000.0;
    int blockSize = 512;

    if (auto* device = audio.getDeviceManager().getCurrentAudioDevice())
    {
        sampleRate = device->getCurrentSampleRate();
        blockSize  = device->getCurrentBufferSizeSamples();
    }

    juce::String error;
    auto instance = audio.getPluginFormatManager().createPluginInstance (description, sampleRate, blockSize, error);

    if (instance == nullptr)
    {
        nodeErrors[node.getId()] = error.isNotEmpty() ? error : juce::String (rc::tr ("Plugin introuvable"));
        return {};
    }

    enableMainBuses (*instance, description.isInstrument);

    // Réglages enregistrés dans le projet
    juce::MemoryBlock data;
    if (node.getPluginState().isNotEmpty() && data.fromBase64Encoding (node.getPluginState()))
        instance->setStateInformation (data.getData(), (int) data.getSize());

    // Le plugin est hébergé dans une enveloppe : actif / bypass / éteint.
    return metering::makeMetered<nodes::PluginNode> (graph, node.getId(), std::move (instance));
}

void ShowEngine::removeGraphNode (const juce::String& nodeId)
{
    auto it = graphNodes.find (nodeId);
    if (it == graphNodes.end())
        return;

    auto& graph = audio.getGraph();

    // Ses prises MIDI invisibles d'abord : elles lisent ce module.
    removeTapsOf (nodeId);

    // Plus aucune prise ne doit être tenue par cette node.
    stopRecorderSession (nodeId);

    for (auto& take : takes)
        if (take != nullptr && rack::trackNodeId (take->trackId) == nodeId)
            detachTake (*take);

    if (onNodeRemoved != nullptr)
        onNodeRemoved (nodeId);   // ferme la fenêtre d'édition de son plugin

    for (auto& [owner, callback] : nodeRemovedCallbacks)
        if (callback != nullptr)
            callback (nodeId);    // la console lâche ses paramètres

    graph.removeNode (it->second);
    graphNodes.erase (it);
}

void ShowEngine::removeTapsOf (const juce::String& nodeId)
{
    auto prefix = nodeId + "#";

    for (auto it = tapNodes.begin(); it != tapNodes.end();)
    {
        if (it->first.startsWith (prefix))
        {
            audio.getGraph().removeNode (it->second);
            it = tapNodes.erase (it);
        }
        else
        {
            ++it;
        }
    }
}

juce::AudioProcessor* ShowEngine::getProcessor (const juce::String& nodeId)
{
    if (auto it = graphNodes.find (nodeId); it != graphNodes.end())
        if (auto node = audio.getGraph().getNodeForId (it->second))
            return node->getProcessor();

    return nullptr;
}

juce::AudioPluginInstance* ShowEngine::getPluginInstance (const juce::String& nodeId)
{
    if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (getProcessor (nodeId)))
        return &wrapper->getPlugin();

    return nullptr;
}

void ShowEngine::capturePluginState (const juce::String& nodeId)
{
    auto node = show->getRackNodeById (nodeId);
    auto* processor = getProcessor (nodeId);

    if (! node.hasSavedState() || processor == nullptr)
        return;

    // Arrêt forcé : le vrai plugin n'est pas chargé, ses réglages sont déjà dans le modèle.
    if (dynamic_cast<nodes::StoppedNode*> (processor) != nullptr)
        return;

    juce::MemoryBlock data;
    processor->getStateInformation (data);
    node.setPluginState (data.toBase64Encoding());
}

metering::OutputMeter* ShowEngine::getOutputMeter (const juce::String& nodeId)
{
    if (nodeId == rack::audioIn)
        return &audio.getGraph().inputMeter;

    return dynamic_cast<metering::OutputMeter*> (getProcessor (nodeId));
}

ShowEngine::PinInfo ShowEngine::getPinInfo (const RackNode& node)
{
    PinInfo info;
    auto type = node.getType();

    if (auto* processor = getProcessor (node.getId()))
    {
        info.numInputs  = processor->getTotalNumInputChannels();
        info.numOutputs = processor->getTotalNumOutputChannels();
        info.midiIn     = processor->acceptsMidi();
        info.midiOut    = processor->producesMidi();

        if (auto* wrapper = dynamic_cast<nodes::PluginNode*> (processor))
            info.inactive = ! wrapper->isActiveNow();

        info.forcedStop = dynamic_cast<nodes::StoppedNode*> (processor) != nullptr;

        if (auto* multi = dynamic_cast<modules::MultiMidiOutput*> (processor))
        {
            // Une broche par sortie en plus active (appareil MIDI absent : broche masquée, câbles gardés)
            for (int k = 0; k < multi->getNumExtraMidiOutputs(); ++k)
                if (multi->isExtraMidiOutputActive (k))
                {
                    info.extraMidiOutputs.add (multi->getExtraMidiOutputName (k));
                    info.extraMidiOutputChannels.push_back (rack::extraMidiChannel (k));
                }

            if (multi->getNumExtraMidiOutputs() > 0)
                info.midiOutName = multi->getMainMidiOutputName();
        }

        if (auto* multi = dynamic_cast<modules::MultiMidiInput*> (processor))
        {
            for (int k = 0; k < multi->getNumExtraMidiInputs(); ++k)
                if (multi->isExtraMidiInputActive (k))
                {
                    info.extraMidiInputs.add (multi->getExtraMidiInputName (k));
                    info.extraMidiInputChannels.push_back (rack::extraMidiChannel (k));
                }

            info.midiInName = multi->getMainMidiInputName();
        }
    }
    else
    {
        auto stored = node.getStoredPins();
        info.numInputs  = stored.numIns;
        info.numOutputs = stored.numOuts;
        info.midiIn     = stored.midiIn;
        info.midiOut    = stored.midiOut;
        info.missing    = node.isPlugin();

        if (auto it = nodeErrors.find (node.getId()); it != nodeErrors.end())
            info.error = it->second;
    }

    // Noms des broches : ceux de l'interface audio pour les entrées / sorties hardware.
    auto activeNames = [] (const juce::StringArray& names, const juce::BigInteger& active)
    {
        juce::StringArray result;
        for (int i = 0; i < names.size(); ++i)
            if (active[i])
                result.add (names[i]);
        return result;
    };

    auto* device = audio.getDeviceManager().getCurrentAudioDevice();

    // Entrées / sorties de l'interface : nommées d'après le canal physique, et
    // renommables (le nom suit le canal, même si d'autres canaux sont activés).
    auto applyHardwareNames = [&node] (juce::StringArray& names, juce::StringArray& keys, bool isInputPin)
    {
        keys = names;

        for (int i = 0; i < names.size(); ++i)
            if (auto custom = node.getPinName (isInputPin, keys[i]); custom.isNotEmpty())
                names.set (i, custom);
    };

    if (type == rack::audioIn && device != nullptr)
    {
        info.outputNames = activeNames (device->getInputChannelNames(), device->getActiveInputChannels());
        applyHardwareNames (info.outputNames, info.outputKeys, false);
    }
    else if (type == rack::audioOut && device != nullptr)
    {
        info.inputNames = activeNames (device->getOutputChannelNames(), device->getActiveOutputChannels());
        applyHardwareNames (info.inputNames, info.inputKeys, true);
    }

    auto fill = [] (juce::StringArray& names, int count)
    {
        while (names.size() < count)
            names.add (count == 2 ? (names.size() == 0 ? "L" : "R") : juce::String (names.size() + 1));
    };

    // Modules hardware : une broche par port monté, côté rack seulement (l'autre côté sert aux
    // câbles cachés vers l'interface). Renommables par numéro de broche.
    if (node.isModule() && modules::isHardwareModule (node.getModuleType()))
    {
        auto moduleType = node.getModuleType();
        auto ports = node.getHardwarePorts();

        if (moduleType == modules::hwAudioIn)
        {
            info.numInputs = 0;
            info.inputNames.clear();
            info.outputNames.clear();
        }
        else if (moduleType == modules::hwAudioOut)
        {
            info.numOutputs = 0;
            info.outputNames.clear();
            info.inputNames.clear();
        }

        if (! modules::isHardwareMidi (moduleType))
        {
            auto& names = moduleType == modules::hwAudioIn ? info.outputNames : info.inputNames;
            auto& keys  = moduleType == modules::hwAudioIn ? info.outputKeys : info.inputKeys;

            for (int k = 0; k < ports.size(); ++k)
            {
                auto custom = node.getPinName (moduleType == modules::hwAudioOut, juce::String (k));
                names.add (custom.isNotEmpty() ? custom : ports[k]);
                keys.add (juce::String (k));
            }
        }

        return info;
    }

    // Modules : broches groupées par entrée / sortie (« 1 L », « 1 R », « 2 L »…).
    if (node.isModule())
    {
        auto perStrip = node.isModuleStereo() ? 2 : 1;

        // Clé de renommage : numéro de l'entrée / sortie (les deux broches d'une paire
        // stéréo partagent le même nom : « Voix L », « Voix R »).
        auto strips = [perStrip, &node] (juce::StringArray& names, juce::StringArray& keys, int count, bool isInputPin)
        {
            auto numStrips = count / juce::jmax (1, perStrip);

            for (int k = 0; k < count; ++k)
            {
                auto strip = k / perStrip;
                auto side = perStrip == 2 ? juce::String (k % 2 == 0 ? "L" : "R") : juce::String();
                auto custom = node.getPinName (isInputPin, juce::String (strip));
                auto base = custom.isNotEmpty() ? custom : (numStrips <= 1 && side.isNotEmpty() ? juce::String() : juce::String (strip + 1));

                names.add ((base + " " + side).trim());
                keys.add (juce::String (strip));
            }
        };

        strips (info.inputNames, info.inputKeys, info.numInputs, true);
        strips (info.outputNames, info.outputKeys, info.numOutputs, false);
    }

    fill (info.inputNames, info.numInputs);
    fill (info.outputNames, info.numOutputs);
    return info;
}

//==============================================================================
// Suivi du modèle
//==============================================================================
void ShowEngine::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    auto rackTree = show->getRackTree();
    auto inRack = tree == rackTree || tree.isAChildOf (rackTree);

    // Réglages d'un LFO ou d'une cible : la table des LFO suffit.
    if (tree.hasType (ids::LFO) || tree.hasType (ids::TARGET))
    {
        needsLfoSync = true;
        triggerAsyncUpdate();
        return;
    }

    // Valeurs portées par des paramètres de nodes : simple synchro, pas de recompilation.
    if ((tree.hasType (ids::TRACK) && (property == ids::volumeDb || property == ids::mute))
         || (tree.hasType (ids::CLICK) && (property == ids::enabled || property == ids::volumeDb)))
    {
        needsParamSync = true;
        triggerAsyncUpdate();
        return;
    }

    // Exclusions des snapshots : tables à refaire.
    if (property == ids::snapshotExcluded || property == ids::snapshotParams)
    {
        snapshotsDirty = true;
        needsCompile = true;
        triggerAsyncUpdate();
        return;
    }

    if (tree.hasType (ids::SNAPSHOTS) || tree.hasType (ids::SNAPSHOT) || tree.hasType (ids::NODEVALUES))
        snapshotsDirty = (property != ids::pcEnabled && property != ids::pcChannel && property != ids::pcDevice
                          && property != ids::name) || snapshotsDirty;

    // L'activité par chanson est compilée avec le show.
    if (property == ids::alwaysActive || property == ids::activeSongs)
    {
        needsCompile = true;
        triggerAsyncUpdate();
        return;
    }

    // Propriétés du rack sans effet sur le son : position, nom, état mémorisé, broches connues.
    if (inRack && (property == ids::x || property == ids::y || property == ids::name
                    || property == ids::pluginState || property == ids::numIns || property == ids::numOuts
                    || property == ids::midiIn || property == ids::midiOut
                    || property == ids::colour || property == ids::padLabel || property == ids::recorderName))
        return;

    modelChanged (tree);
}

void ShowEngine::nodeListChanged (const juce::ValueTree& child)
{
    // Snapshot ajouté, retiré, recapturé
    if (child.hasType (ids::SNAPSHOT) || child.hasType (ids::NODEVALUES))
        snapshotsDirty = true;

    if (child.hasType (ids::NODE))
        snapshotsDirty = true;

    if (child.hasType (ids::NODE))
    {
        needsCompile = true;   // l'activité par chanson est compilée avec le show
        triggerAsyncUpdate();
    }
}

void ShowEngine::modelChanged (const juce::ValueTree& where)
{
    auto rackTree = show->getRackTree();

    if (where == rackTree || where.isAChildOf (rackTree))
        needsRackSync = true;
    else
        needsCompile = true;

    triggerAsyncUpdate();
}

void ShowEngine::handleAsyncUpdate()
{
    auto compileNeeded = needsCompile, rackSyncNeeded = needsRackSync, paramSyncNeeded = needsParamSync;
    auto lfoSyncNeeded = needsLfoSync;
    needsCompile = needsRackSync = needsParamSync = needsLfoSync = false;

    if (lfoSyncNeeded && ! compileNeeded && ! rackSyncNeeded)
        rebuildMidiMappings();   // assignations MIDI et table des LFO

    if (compileNeeded)
        compile();          // resynchronise aussi le rack (et les paramètres)
    else if (rackSyncNeeded)
        syncRack();         // resynchronise aussi les paramètres
    else if (paramSyncNeeded)
        syncNodeParameters();
}

void ShowEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Changement de périphérique (nombre de canaux…) : on refait les connexions manquantes.
    syncRack();
}

//==============================================================================
// Transport et navigation
//==============================================================================
void ShowEngine::play()
{
    handleUpdateNowIfNeeded();
    audio.getGraph().play();
}

void ShowEngine::stop (Source source)
{
    auto loop = currentLoop();

    // Boucle à terminer : arrêt à la fin du tour ; deuxième appui : tout de suite.
    if (loop.finish && ! isSecondTap (LoopCommand::stop, source, transport::pendingStop))
    {
        audio.getGraph().requestLoopExit (transport::pendingStop, loop.part);
        updatePlayheadInfo();
        return;
    }

    lastLoopTap = {};
    audio.getGraph().stop();
    updatePlayheadInfo();
}

void ShowEngine::panic()
{
    lastLoopTap = {};
    audio.getGraph().stop();
    audio.getGraph().panic();
}
void ShowEngine::togglePlay (Source source)   { if (isPlaying()) stop (source); else play(); }

ShowEngine::LoopContext ShowEngine::currentLoop() const
{
    LoopContext loop;

    if (! isPlaying())
        return loop;

    auto song = currentSong();
    if (! song.isValid())
        return loop;

    // La boucle de partie (la plus intérieure) passe avant celle de la chanson.
    if (auto part = song.getPart (currentPartIndex()); part.isValid() && part.isLoop())
    {
        loop.active = true;
        loop.finish = part.getLoopExit() == LoopExit::finish;
        loop.part = currentPartIndex();
    }
    else if (song.getEndAction() == EndAction::loop)
    {
        loop.active = true;
        loop.finish = song.getLoopExit() == LoopExit::finish;
        loop.part = -1;
    }

    return loop;
}

bool ShowEngine::isSecondTap (LoopCommand command, Source source, int expectedPending)
{
    auto now = juce::Time::getMillisecondCounter();
    auto state = audio.getGraph().getTransportState();

    // Deuxième appui : même commande, même source, moins de 2 s, sortie toujours en attente.
    auto second = lastLoopTap.command == command && lastLoopTap.source == source
                   && now - lastLoopTap.time < 2000 && state.pending == expectedPending;

    lastLoopTap = second ? LoopTap() : LoopTap { command, source, now };
    return second;
}
bool ShowEngine::isPlaying() const        { return audio.getGraph().getTransportState().playing; }

void ShowEngine::setClickEnabled (bool on)    { show->getClick().setEnabled (on); }
bool ShowEngine::isClickEnabled() const       { return show->getClick().isEnabled(); }

int ShowEngine::currentEntryIndex() const
{
    auto total = show->getSetlistSize() + show->getNumSongs();
    return total > 0 ? juce::jlimit (0, total - 1, audio.getGraph().getTransportState().entry) : 0;
}

int ShowEngine::getCurrentSetlistEntry() const
{
    auto index = currentEntryIndex();
    return index < show->getSetlistSize() ? index : -1;
}

Song ShowEngine::currentSong() const
{
    auto index = currentEntryIndex();
    auto setlistSize = show->getSetlistSize();
    return index < setlistSize ? show->getSetlistSong (index) : show->getSong (index - setlistSize);
}

void ShowEngine::setFocusedSong (const Song& song)
{
    focusedSongId = song.isValid() ? song.getId() : juce::String();
}

Song ShowEngine::getFocusedSong() const
{
    auto song = show->getSongById (focusedSongId);
    return song.isValid() ? song : currentSong();
}

double ShowEngine::currentSeconds() const
{
    return audio.getGraph().getTransportState().seconds;
}

void ShowEngine::goToSetlistEntry (int entryIndex)
{
    handleUpdateNowIfNeeded();

    if (! juce::isPositiveAndBelow (entryIndex, show->getSetlistSize()))
        return;

    audio.getGraph().locate (entryIndex, 0.0);
    updatePlayheadInfo();
}

// Hors setlist (prévisualisation), « suivante » et « précédente » ramènent au début de la setlist.
void ShowEngine::nextSong (Source source)
{
    // Chanson en boucle à terminer : sortie à la fin du tour ; deuxième appui : tout de suite.
    // (Dans une partie en boucle, « chanson suivante » ignore la boucle.)
    if (auto loop = currentLoop(); loop.finish && loop.part < 0
         && ! isSecondTap (LoopCommand::nextSong, source, transport::pendingExit))
    {
        audio.getGraph().requestLoopExit (transport::pendingExit, -1);
        updatePlayheadInfo();
        return;
    }

    lastLoopTap = {};
    auto e = getCurrentSetlistEntry();
    goToSetlistEntry (e < 0 ? 0 : e + 1);
}

void ShowEngine::previousSong()
{
    lastLoopTap = {};
    auto e = getCurrentSetlistEntry();
    goToSetlistEntry (e < 0 ? 0 : e - 1);
}

void ShowEngine::setPositionInSong (const Song& song, double beatInSong)
{
    handleUpdateNowIfNeeded();

    if (! song.isValid())
        return;

    // Chanson déjà en cours : on reste sur la même entrée (utile si elle figure
    // plusieurs fois dans la setlist). Sinon, son entrée de setlist, et à défaut
    // son entrée de prévisualisation.
    auto entry = currentSong().getId() == song.getId() ? currentEntryIndex()
                                                       : show->findSetlistEntry (song.getId());
    if (entry < 0)
        entry = show->getSetlistSize() + show->indexOfSong (song);

    auto beat = juce::jlimit (0.0, song.getLengthInBeats(), beatInSong);
    audio.getGraph().locate (entry, song.beatToSeconds (beat));
    updatePlayheadInfo();
}

int ShowEngine::currentPartIndex() const
{
    auto song = currentSong();
    if (! song.isValid())
        return -1;

    auto timeline = song.getTimeline();
    auto bar = timeline.beatToBarBeat (song.secondsToBeat (currentSeconds())).bar;
    return musical::partIndexAtBar (song.getPartBars(), bar);
}

void ShowEngine::goToPart (int partIndex)
{
    auto song = currentSong();
    auto part = song.isValid() ? song.getPart (partIndex) : Part();

    if (part.isValid())
        setPositionInSong (song, song.getTimeline().barToBeat (part.getBar()));
}

void ShowEngine::nextPart (Source source)
{
    auto song = currentSong();
    if (! song.isValid())
        return;

    // Partie en boucle à terminer : sortie à la fin du tour ; deuxième appui : tout de suite.
    if (auto loop = currentLoop(); loop.finish && loop.part >= 0
         && ! isSecondTap (LoopCommand::nextPart, source, transport::pendingExit))
    {
        audio.getGraph().requestLoopExit (transport::pendingExit, loop.part);
        updatePlayheadInfo();
        return;
    }

    auto next = currentPartIndex() + 1;

    if (next < song.getNumParts())
    {
        lastLoopTap = {};
        goToPart (next);
    }
    else
    {
        nextSong (source);   // après la dernière partie : règles de la chanson suivante
    }
}

void ShowEngine::previousPart()
{
    lastLoopTap = {};
    auto song = currentSong();
    auto index = currentPartIndex();

    if (! song.isValid() || index < 0)
        return;

    // Comme dans une DAW : déjà avancé dans la partie -> retour à son début ;
    // sinon, partie précédente.
    auto partStart = song.getTimeline().barToBeat (song.getPart (index).getBar());
    auto now = song.secondsToBeat (currentSeconds());

    goToPart (now - partStart > 1.0 ? index : juce::jmax (0, index - 1));
}

//==============================================================================
// Suivi de la lecture
//==============================================================================
void ShowEngine::timerCallback()
{
    updatePlayheadInfo();
    releaseRetired (false);
    pullParametersToModel();
    manageRecording();
    manageRecorderModules();
    manageMacros();

    // Quand le transport change de chanson (enchaînement, navigation), la timeline suit.
    auto playingId = currentSong().getId();

    if (playingId != lastTransportSongId)
    {
        lastTransportSongId = playingId;
        focusedSongId = playingId;
    }
}

void ShowEngine::updatePlayheadInfo()
{
    PlayheadInfo info;
    auto state = audio.getGraph().getTransportState();

    info.isPlaying    = state.playing;
    info.setlistSize  = show->getSetlistSize();
    info.setlistEntry = getCurrentSetlistEntry();

    auto song = currentSong();

    if (song.isValid())
    {
        auto timeline   = song.getTimeline();
        auto beatInSong = song.secondsToBeat (juce::jmin (state.seconds, song.getLengthInSeconds()));
        auto bb         = timeline.beatToBarBeat (beatInSong);
        auto sig        = timeline.timeSigAtBar (bb.bar);

        info.betweenSongs = false;
        info.songIndex    = show->indexOfSong (song);
        info.beatInSong   = beatInSong;
        info.songName     = song.getName();
        info.bar          = bb.bar;
        info.beat         = bb.beat / musical::pulseLength (sig);   // en pulsations (croches en 7/8)
        info.tempo        = song.getTempoAt (beatInSong);
        info.numerator    = sig.numerator;
        info.denominator  = sig.denominator;
        info.partIndex    = musical::partIndexAtBar (song.getPartBars(), bb.bar);

        if (info.partIndex >= 0)
            info.partName = song.getPart (info.partIndex).getName();

        // Boucle en cours, et sortie en attente
        auto partLoops = info.partIndex >= 0 && song.getPart (info.partIndex).isLoop();
        info.inPartLoop  = partLoops;
        info.inSongLoop  = ! partLoops && song.getEndAction() == EndAction::loop;
        info.loopPending = state.playing ? state.pending : transport::pendingNone;

        if (info.loopPending == transport::pendingStop)
            info.loopStatus = rc::tr ("↻ Arrêt à la fin de la boucle");
        else if (info.loopPending == transport::pendingExit)
            info.loopStatus = state.pendingPart >= 0 ? rc::tr ("↻ Sortie de la partie à la fin de la boucle")
                                                     : rc::tr ("↻ Chanson suivante à la fin de la boucle");
        else if (info.inPartLoop)
            info.loopStatus = rc::tr ("↻ Partie en boucle");
        else if (info.inSongLoop)
            info.loopStatus = rc::tr ("↻ Chanson en boucle");
    }

    playhead = info;
}

//==============================================================================
// Fichiers audio
//==============================================================================
bool ShowEngine::canReadAudioFile (const juce::File& file)
{
    return formatManager.findFormatForFileExtension (file.getFileExtension()) != nullptr;
}

double ShowEngine::getAudioFileLength (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0)
        return 0.0;

    return (double) reader->lengthInSamples / reader->sampleRate;
}

float ShowEngine::getPeakLevel (const juce::File& file, double startSeconds, double lengthSeconds)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return 0.0f;

    auto first = juce::jlimit ((juce::int64) 0, reader->lengthInSamples,
                               (juce::int64) (startSeconds * reader->sampleRate));
    auto count = juce::jlimit ((juce::int64) 0, reader->lengthInSamples - first,
                               (juce::int64) (lengthSeconds * reader->sampleRate));

    std::vector<juce::Range<float>> levels ((size_t) reader->numChannels);
    reader->readMaxLevels (first, count, levels.data(), (int) reader->numChannels);

    float peak = 0.0f;
    for (auto& range : levels)
        peak = juce::jmax (peak, std::abs (range.getStart()), std::abs (range.getEnd()));

    return peak;
}
