#include "TimelineView.h"
#include "../App/AppInfo.h"
#include "MidiLearnView.h"
#include "MidiImport.h"
#include "Dialogs.h"
#include "ParameterText.h"
#include "Strings.h"
#include "Theme.h"
#include "Icons.h"

using namespace rc;

namespace
{
    const juce::Colour eventColour    (0xff3d7ab8);
    const juce::Colour midiColour     (0xff43a047);
    const juce::Colour automationColour (0xffffb74d);
    const juce::Colour snapshotColour   (0xff81c784);   // comme les appels de snapshot de la piste de contrôle
    const juce::Colour missingColour  (0xffc0392b);
    const juce::Colour playheadColour (0xffff5252);

    const juce::Colour partColours[] = {
        juce::Colour (0xff5c6bc0), juce::Colour (0xff26a69a), juce::Colour (0xffef6c00),
        juce::Colour (0xffab47bc), juce::Colour (0xff66bb6a), juce::Colour (0xffec407a)
    };

    juce::Colour partColour (int index)
    {
        return partColours[index % juce::numElementsInArray (partColours)];
    }
}

//==============================================================================
// Éditeur d'un événement de contrôle (dans une bulle)
//==============================================================================
namespace
{
    class ControlEditorView : public juce::Component
    {
    public:
        ControlEditorView (ShowEngine& e, juce::String song, juce::String control)
            : engine (e), songId (std::move (song)), controlId (std::move (control))
        {
            auto c = get();
            auto kind = c.getKind();

            title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));
            title.setText (kind == ControlEvent::Kind::tempo   ? ui::text ("Changement de tempo")
                         : kind == ControlEvent::Kind::timeSig ? ui::text ("Changement de signature")
                                                               : ui::text ("Appel de snapshot"),
                           juce::dontSendNotification);
            addAndMakeVisible (title);

            if (kind == ControlEvent::Kind::tempo)
            {
                tempo.setSliderStyle (juce::Slider::LinearBar);
                tempo.setRange (20.0, 300.0, 0.1);
                tempo.setTextValueSuffix (" BPM");
                tempo.setValue (c.getTempo(), juce::dontSendNotification);
                tempo.onDragStart = [this] { begin(); };
                tempo.onValueChange = [this]
                {
                    if (! tempo.isMouseButtonDown())
                        begin();
                    get().setTempo (tempo.getValue(), ramp.getToggleState());
                };

                ramp.setButtonText (ui::text ("Progressif jusqu'au tempo suivant"));
                ramp.setToggleState (c.hasTempoRamp(), juce::dontSendNotification);
                ramp.onClick = [this] { begin(); get().setTempo (tempo.getValue(), ramp.getToggleState()); };

                addAndMakeVisible (tempo);
                addAndMakeVisible (ramp);
            }
            else if (kind == ControlEvent::Kind::timeSig)
            {
                numerator.setSliderStyle (juce::Slider::IncDecButtons);
                numerator.setRange (1, 32, 1);
                numerator.setValue (c.getNumerator(), juce::dontSendNotification);
                numerator.onValueChange = [this] { applyTimeSig(); };

                for (int d : { 1, 2, 4, 8, 16 })
                    denominator.addItem (juce::String (d), d);
                denominator.setSelectedId (c.getDenominator(), juce::dontSendNotification);
                denominator.onChange = [this] { applyTimeSig(); };

                addAndMakeVisible (numerator);
                addAndMakeVisible (denominator);
            }
            else
            {
                auto& show = engine.getShow();
                for (int i = 0; i < show.getNumSnapshots(); ++i)
                    snapshot.addItem (show.getSnapshot (i).getName(), i + 1);

                snapshot.setSelectedId (show.indexOfSnapshot (c.getSnapshotId()) + 1, juce::dontSendNotification);
                snapshot.onChange = [this]
                {
                    auto index = snapshot.getSelectedId() - 1;
                    if (index >= 0)
                    {
                        begin();
                        get().setSnapshotId (engine.getShow().getSnapshot (index).getId());
                    }
                };

                addAndMakeVisible (snapshot);
            }

            remove.setButtonText (ui::text ("Supprimer"));
            remove.onClick = [this]
            {
                begin();
                engine.getShow().getSongById (songId).removeControl (get());

                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
            };
            addAndMakeVisible (remove);

            setSize (320, kind == ControlEvent::Kind::tempo ? 150 : 120);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            title.setBounds (r.removeFromTop (24));
            r.removeFromTop (8);
            remove.setBounds (r.removeFromBottom (26).removeFromRight (100));

            if (tempo.isVisible())
            {
                tempo.setBounds (r.removeFromTop (26));
                r.removeFromTop (4);
                ramp.setBounds (r.removeFromTop (24));
            }
            else if (numerator.isVisible())
            {
                auto row = r.removeFromTop (26);
                numerator.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
                row.removeFromLeft (8);
                denominator.setBounds (row);
            }
            else
            {
                snapshot.setBounds (r.removeFromTop (26));
            }
        }

    private:
        ControlEvent get()   { return engine.getShow().getSongById (songId).getControlById (controlId); }
        void begin()         { engine.getShow().getUndoManager().beginNewTransaction(); }

        void applyTimeSig()
        {
            if (denominator.getSelectedId() <= 0)
                return;

            begin();
            get().setTimeSig ((int) numerator.getValue(), denominator.getSelectedId());
        }

        ShowEngine& engine;
        const juce::String songId, controlId;
        juce::Label title;
        juce::Slider tempo, numerator;
        juce::ToggleButton ramp;
        juce::ComboBox denominator, snapshot;
        juce::TextButton remove;
    };
}

//==============================================================================
// En-tête de piste : nom, mute, solo, volume
//==============================================================================
class TimelineView::TrackHeader : public juce::Component
{
public:
    TrackHeader (TimelineView& o, juce::String id) : trackId (std::move (id)), owner (o)
    {
        name.setEditable (false, true, false);   // double-clic pour renommer
        name.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
        name.onTextChange = [this]
        {
            if (auto t = track(); t.isValid() && t.getName() != name.getText())
            {
                owner.beginEdit();
                t.setName (name.getText());
            }
        };

        muteButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().mute);
        soloButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().solo);

        muteButton.onClick = [this]
        {
            if (auto t = track(); t.isValid()) { owner.beginEdit(); t.setMuted (! t.isMuted()); }
        };

        soloButton.onClick = [this]
        {
            if (auto t = track(); t.isValid()) { owner.beginEdit(); t.setSolo (! t.isSolo()); }
        };

        armButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().arm);
        armButton.setTooltip (ui::text ("Armer la piste : elle enregistre quand « Rec » est actif et que la lecture tourne"));
        armButton.onClick = [this]
        {
            if (auto t = track(); t.isValid()) t.setArmed (! t.isArmed());
        };

        monitorButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().monitor);
        monitorButton.setTooltip (ui::text ("Écouter l'entrée de la piste (câblée dans le rack)"));
        monitorButton.onClick = [this]
        {
            if (auto t = track(); t.isValid()) t.setMonitoring (! t.isMonitoring());
        };

        volume.setSliderStyle (juce::Slider::LinearBar);
        volume.setRange (-60.0, 12.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setTextValueSuffix (" dB");
        volume.setNumDecimalPlacesToDisplay (1);
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.onDragStart = [this] { owner.beginEdit(); };
        volume.onValueChange = [this]
        {
            if (! volume.isMouseButtonDown())
                owner.beginEdit();

            if (auto t = track(); t.isValid())
                t.setVolumeDb (volume.getValue());
        };

        for (int c = 1; c <= 16; ++c)
            channelBox.addItem (ui::text ("Canal ") + juce::String (c), c);

        channelBox.onChange = [this]
        {
            if (auto t = track(); t.isValid() && channelBox.getSelectedId() != t.getMidiChannel())
            {
                owner.beginEdit();
                t.setMidiChannel (channelBox.getSelectedId());
            }
        };

        for (auto* c : std::initializer_list<juce::Component*> { &name, &muteButton, &soloButton, &armButton, &monitorButton, &volume, &channelBox })
        {
            addAndMakeVisible (c);
            c->setWantsKeyboardFocus (false);
        }

        refresh();
    }

    void refresh()
    {
        auto t = track();
        if (! t.isValid())
            return;

        if (! name.isBeingEdited())
            name.setText (t.getName(), juce::dontSendNotification);

        muteButton.setToggleState (t.isMuted(), juce::dontSendNotification);
        soloButton.setToggleState (t.isSolo(), juce::dontSendNotification);
        volume.setValue (t.getVolumeDb(), juce::dontSendNotification);
        channelBox.setSelectedId (t.getMidiChannel(), juce::dontSendNotification);
        armButton.setToggleState (t.isArmed(), juce::dontSendNotification);
        monitorButton.setToggleState (t.isMonitoring(), juce::dontSendNotification);
        monitorButton.setVisible (! t.isMidi());

        // Piste MIDI : pas de volume audio, un canal de sortie.
        volume.setVisible (! t.isMidi());
        channelBox.setVisible (t.isMidi());
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto bg = findColour (juce::ResizableWindow::backgroundColourId).darker (0.15f);

        if (owner.selectedTrackId == trackId)
            bg = bg.brighter (0.12f);

        g.fillAll (bg);

        // Liseré : bleu pour l'audio, vert pour le MIDI
        auto t = track();
        g.setColour ((t.isValid() && t.isMidi() ? midiColour : eventColour).withAlpha (0.9f));
        g.fillRect (0, 0, 4, getHeight());

        if (t.isValid() && t.isMidi())
        {
            g.setColour (midiColour);
            g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
            g.drawText ("MIDI", getLocalBounds().reduced (10, 6).removeFromBottom (16), juce::Justification::bottomRight);
        }

        g.setColour (findColour (juce::ListBox::outlineColourId).withAlpha (0.4f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 6);
        auto top = r.removeFromTop (26);
        armButton.setBounds (top.removeFromRight (28));
        top.removeFromRight (4);
        soloButton.setBounds (top.removeFromRight (28));
        top.removeFromRight (4);
        muteButton.setBounds (top.removeFromRight (28));
        top.removeFromRight (4);
        name.setBounds (top);

        r.removeFromTop (8);
        auto row = r.removeFromTop (24);
        monitorButton.setBounds (row.removeFromRight (28));
        row.removeFromRight (4);
        volume.setBounds (row);
        channelBox.setBounds (row.withWidth (juce::jmin (110, row.getWidth())));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            owner.showTrackMenu (trackId);
        else
            owner.selectTrack (trackId);
    }

    rc::Track track()   { return owner.show().getTrackById (trackId); }

    const juce::String trackId;

private:
    TimelineView& owner;
    juce::Label name;
    juce::TextButton muteButton { "M" }, soloButton { "S" }, armButton { "R" }, monitorButton { "I" };
    juce::Slider volume;
    juce::ComboBox channelBox;
};

//==============================================================================
// En-tête d'une ligne d'automation : paramètre, valeur actuelle, activée ou non
//==============================================================================
class TimelineView::AutomationHeader : public juce::Component
{
public:
    AutomationHeader (TimelineView& o, juce::String id) : laneId (std::move (id)), owner (o)
    {
        title.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
        title.setInterceptsMouseClicks (false, false);
        value.setFont (juce::Font (juce::FontOptions (12.0f)));
        value.setInterceptsMouseClicks (false, false);
        value.setColour (juce::Label::textColourId, owner.currentSong().getAutomationLaneById (laneId).isSnapshotLane()
                                                       ? snapshotColour : automationColour);

        enabledButton.setButtonText (ui::text ("Active"));
        enabledButton.setTooltip (owner.currentSong().getAutomationLaneById (laneId).isSnapshotLane()
                                    ? ui::text ("Décochée : les appels de snapshot de cette chanson sont coupés")
                                    : ui::text ("Décochée : la courbe n'est pas jouée"));
        enabledButton.onClick = [this]
        {
            if (auto l = lane(); l.isValid())
            {
                owner.beginEdit();
                l.setEnabled (enabledButton.getToggleState());
            }
        };

        for (auto* c : std::initializer_list<juce::Component*> { &title, &value, &enabledButton })
        {
            addAndMakeVisible (c);
            c->setWantsKeyboardFocus (false);
        }

        refresh();
    }

    void refresh()
    {
        auto l = lane();
        if (! l.isValid())
            return;

        title.setText (owner.automationTitle (l), juce::dontSendNotification);
        title.setTooltip (title.getText());
        enabledButton.setToggleState (l.isEnabled(), juce::dontSendNotification);
        updateValue();
    }

    /** Valeur actuelle du paramètre (suit la lecture). */
    void updateValue()
    {
        auto l = lane();
        juce::String text = ui::text ("(paramètre introuvable)");

        if (l.isSnapshotLane())
            text = ui::text ("En cours : ") + owner.currentSnapshotName();
        else if (auto* p = l.isValid() ? owner.automationParameter (l) : nullptr)
            text = p->getCurrentValueAsText() + " " + p->getLabel();

        if (text != value.getText())
            value.setText (text.trim(), juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.22f));
        auto l = lane();
        g.setColour ((l.isSnapshotLane() ? snapshotColour : automationColour).withAlpha (l.isEnabled() ? 0.9f : 0.3f));
        g.fillRect (0, 0, 4, getHeight());
        g.setColour (findColour (juce::ListBox::outlineColourId).withAlpha (0.4f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 4);
        title.setBounds (r.removeFromTop (20));
        auto row = r.removeFromTop (24);
        enabledButton.setBounds (row.removeFromRight (70));
        value.setBounds (row);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            owner.showAutomationLaneMenu (laneId);
    }

    rc::AutomationLane lane()   { return owner.currentSong().getAutomationLaneById (laneId); }

    const juce::String laneId;

private:
    TimelineView& owner;
    juce::Label title, value;
    juce::ToggleButton enabledButton;
};

//==============================================================================
TimelineView::TimelineView (ShowEngine& e) : engine (e)
{
    songLabel.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));

    hintLabel.setText (ui::text ("Glissez des fichiers audio ou MIDI ici  ·  Ctrl + molette : zoom  ·  Alt : sans magnétisme"),
                       juce::dontSendNotification);
    hintLabel.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.55f));
    hintLabel.setJustificationType (juce::Justification::centredRight);

    addTrackButton.setButtonText (ui::text ("Piste"));
    ui::icons::set (addTrackButton, "plus");
    importButton.setButtonText (ui::text ("Importer…"));
    ui::icons::set (importButton, "file-input");
    automationButton.setButtonText ("Automation");
    ui::icons::set (automationButton, "plus");
    automationButton.onClick = [this] { showAddAutomationMenu(); };
    ui::icons::set (zoomOutButton, "zoom-out");
    ui::icons::set (zoomInButton, "zoom-in");
    snapToggle.setButtonText (ui::text ("Magnétisme"));
    snapToggle.setToggleState (true, juce::dontSendNotification);

    addTrackButton.onClick = [this] { showAddTrackMenu(); };

    importButton.onClick = [this]
    {
        auto info = engine.getPlayheadInfo();
        auto song = currentSong();
        auto start = (song.isValid() && info.songIndex == show().indexOfSong (song)) ? info.beatInSong : 0.0;
        chooseFilesToImport (start, selectedTrackId);
    };

    zoomInButton.onClick  = [this] { zoomAround ((float) getLaneArea().getCentreX(), 1.5); };
    zoomOutButton.onClick = [this] { zoomAround ((float) getLaneArea().getCentreX(), 1.0 / 1.5); };

    for (auto* c : std::initializer_list<juce::Component*> {
             &songLabel, &hintLabel, &addTrackButton, &importButton, &automationButton, &zoomOutButton, &zoomInButton,
             &snapToggle, &headerContainer, &hScroll })
        addAndMakeVisible (c);

    for (auto* b : std::initializer_list<juce::Button*> {
             &addTrackButton, &importButton, &automationButton, &zoomOutButton, &zoomInButton, &snapToggle })
        b->setWantsKeyboardFocus (false);

    hScroll.addListener (this);
    hScroll.setAutoHide (false);

    setWantsKeyboardFocus (true);
    engine.addChangeListener (this);
    attachToShow();
    startTimerHz (30);
}

TimelineView::~TimelineView()
{
    midiEditorWindow = nullptr;
    engine.removeChangeListener (this);
    listenedState.removeListener (this);

    for (auto& [path, thumb] : thumbnails)
        thumb->removeChangeListener (this);
}

//==============================================================================
// Accès
//==============================================================================
Song TimelineView::currentSong()
{
    // La chanson sélectionnée dans l'onglet Show (bibliothèque ou setlist),
    // qui suit aussi le transport quand il change de chanson.
    return engine.getFocusedSong();
}

int TimelineView::trackIndexOf (const juce::String& trackId)
{
    for (int i = 0; i < numTracks(); ++i)
        if (trackAt (i).getId() == trackId)
            return i;

    return -1;
}

int TimelineView::trackIndexAt (float y)
{
    auto lane = getLaneArea();
    if (y < (float) lane.getY())
        return -1;

    auto index = (int) std::floor ((y - (float) lane.getY() + scrollY) / (float) trackHeight);
    return juce::isPositiveAndBelow (index, numTracks()) ? index : -1;
}

//==============================================================================
// Géométrie
//==============================================================================
juce::Rectangle<int> TimelineView::getRulerArea() const
{
    return { headerWidth, toolbarHeight, juce::jmax (0, getWidth() - headerWidth), partsStripHeight + barsStripHeight };
}

juce::Rectangle<int> TimelineView::getControlArea() const
{
    return { headerWidth, toolbarHeight + partsStripHeight + barsStripHeight,
             juce::jmax (0, getWidth() - headerWidth), controlLaneHeight };
}

juce::Rectangle<int> TimelineView::getLaneArea() const
{
    auto top = toolbarHeight + partsStripHeight + barsStripHeight + controlLaneHeight;
    return { headerWidth, top, juce::jmax (0, getWidth() - headerWidth),
             juce::jmax (0, getHeight() - top - scrollBarHeight) };
}

float TimelineView::beatToX (double beat) const
{
    return (float) headerWidth + (float) ((beat - scrollBeat) * pixelsPerBeat);
}

double TimelineView::xToBeat (float x) const
{
    return scrollBeat + (double) (x - (float) headerWidth) / pixelsPerBeat;
}

float TimelineView::trackTop (int index) const
{
    return (float) getLaneArea().getY() + (float) (index * trackHeight) - scrollY;
}

double TimelineView::visibleBeats() const
{
    return getLaneArea().getWidth() / pixelsPerBeat;
}

TimelineView::EventGeometry TimelineView::geometryOf (const Song& song, const AudioEvent& event)
{
    EventGeometry geo;
    auto index = trackIndexOf (event.getTrackId());

    auto startSeconds = song.beatToSeconds (event.getStartBeat());
    auto endBeat      = song.secondsToBeat (startSeconds + event.getLength());

    auto x1 = beatToX (event.getStartBeat());
    auto x2 = beatToX (endBeat);
    auto y  = trackTop (index) + 2.0f;

    geo.bounds   = { x1, y, juce::jmax (2.0f, x2 - x1), (float) trackHeight - 4.0f };
    geo.fadeInX  = beatToX (song.secondsToBeat (startSeconds + event.getFadeIn()));
    geo.fadeOutX = beatToX (song.secondsToBeat (startSeconds + event.getLength() - event.getFadeOut()));
    geo.songEndX = beatToX (song.getLengthInBeats());
    return geo;
}

double TimelineView::snapBeat (const Song& song, double beat, const juce::ModifierKeys& mods) const
{
    if (! snapToggle.getToggleState() || mods.isAltDown())
        return beat;

    auto timeline = song.getTimeline();

    // En zoom arrière, on aimante sur les mesures plutôt que sur les pulsations.
    if (pixelsPerBeat < 8.0)
    {
        auto bar   = timeline.beatToBarBeat (juce::jmax (0.0, beat)).bar;
        auto start = timeline.barToBeat (bar);
        auto next  = timeline.barToBeat (bar + 1);
        return beat - start < next - beat ? start : next;
    }

    return timeline.snapToPulse (beat);
}

TimelineView::Hit TimelineView::hitTestAt (juce::Point<float> p)
{
    if (getRulerArea().toFloat().contains (p))
        return { {}, DragMode::playhead };

    if (getControlArea().toFloat().contains (p))
    {
        auto id = controlAt (p);
        return { id, id.isNotEmpty() ? DragMode::control : DragMode::none };
    }

    auto song = currentSong();
    if (! song.isValid() || ! getLaneArea().toFloat().contains (p))
        return {};

    // Clips MIDI
    for (int i = song.getNumMidiClips(); --i >= 0;)
    {
        auto clip = song.getMidiClip (i);
        if (! isMidiTrack (clip.getTrackId()))
            continue;

        auto r = midiClipBounds (song, clip);
        if (! r.contains (p))
            continue;

        if (r.getWidth() > 16.0f && p.x > r.getRight() - 6.0f)
            return { clip.getId(), DragMode::trimEnd };

        return { clip.getId(), DragMode::move };
    }

    // Du dernier dessiné (au-dessus) au premier.
    for (int i = song.getNumEvents(); --i >= 0;)
    {
        auto event = song.getEvent (i);
        if (trackIndexOf (event.getTrackId()) < 0)
            continue;

        auto geo = geometryOf (song, event);
        auto r = geo.bounds;

        if (! r.contains (p))
            continue;

        if (r.getWidth() > 40.0f && p.y < r.getY() + 12.0f)
        {
            if (std::abs (p.x - geo.fadeInX) <= 7.0f)       return { event.getId(), DragMode::fadeIn };
            if (std::abs (p.x - geo.fadeOutX) <= 7.0f)      return { event.getId(), DragMode::fadeOut };
            if (std::abs (p.x - r.getCentreX()) <= 9.0f)    return { event.getId(), DragMode::gain };
        }

        if (p.x < r.getX() + 6.0f)      return { event.getId(), DragMode::trimStart };
        if (p.x > r.getRight() - 6.0f)  return { event.getId(), DragMode::trimEnd };
        return { event.getId(), DragMode::move };
    }

    return {};
}

//==============================================================================
// Dessin
//==============================================================================
void TimelineView::paint (juce::Graphics& g)
{
    auto bg = findColour (juce::ResizableWindow::backgroundColourId);
    g.fillAll (bg);

    // Barre d'outils et coin haut gauche
    g.setColour (bg.darker (0.3f));
    g.fillRect (0, 0, getWidth(), toolbarHeight);
    g.fillRect (0, toolbarHeight, headerWidth, partsStripHeight + barsStripHeight + controlLaneHeight);

    g.setColour (findColour (juce::Label::textColourId).withAlpha (0.6f));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.drawText (ui::text ("Contrôles"), getControlArea().withX (10).withWidth (headerWidth - 20),
                juce::Justification::centredLeft);

    auto song = currentSong();

    if (! song.isValid())
    {
        g.setColour (findColour (juce::Label::textColourId).withAlpha (0.6f));
        g.drawText (ui::text ("Aucune chanson : créez-en une dans l'onglet Show."),
                    getLaneArea(), juce::Justification::centred);
        return;
    }

    paintRuler (g, song);
    paintControls (g, song);
    paintLanes (g, song);
    paintPlayhead (g);
}

//==============================================================================
// Piste de contrôle
//==============================================================================
juce::String TimelineView::controlLabel (const ControlEvent& c)
{
    switch (c.getKind())
    {
        case ControlEvent::Kind::tempo:
            return juce::String (c.getTempo(), 1) + " BPM" + (c.hasTempoRamp() ? ui::text (" ↗") : juce::String());

        case ControlEvent::Kind::timeSig:
            return juce::String (c.getNumerator()) + "/" + juce::String (c.getDenominator());

        case ControlEvent::Kind::snapshot:
        default:
        {
            auto index = show().indexOfSnapshot (c.getSnapshotId());
            return ui::text ("◆ ") + (index >= 0 ? show().getSnapshot (index).getName() : juce::String ("?"));
        }
    }
}

juce::Rectangle<float> TimelineView::controlTag (const Song& song, const ControlEvent& c, const musical::SongTimeline& timeline)
{
    auto area = getControlArea().toFloat();
    auto x = beatToX (song.getControlBeat (c, timeline));
    auto width = 14.0f + 7.0f * (float) controlLabel (c).length();
    return { x, area.getY() + 4.0f, width, area.getHeight() - 8.0f };
}

juce::String TimelineView::controlAt (juce::Point<float> p)
{
    auto song = currentSong();
    if (! song.isValid())
        return {};

    auto timeline = song.getTimeline();

    auto snapshotsHere = ! song.getSnapshotLane().isValid();   // sinon : sur la ligne « Snapshots »

    for (int i = song.getNumControls(); --i >= 0;)
    {
        auto c = song.getControl (i);
        if (c.getKind() == ControlEvent::Kind::snapshot && ! snapshotsHere)
            continue;

        if (controlTag (song, c, timeline).expanded (3.0f, 0.0f).contains (p))
            return c.getId();
    }

    return {};
}

void TimelineView::paintControls (juce::Graphics& g, const Song& song)
{
    auto area = getControlArea();

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).darker (0.12f));
    g.fillRect (area);

    auto timeline = song.getTimeline();
    g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));

    auto snapshotsHere = ! song.getSnapshotLane().isValid();   // sinon : sur la ligne « Snapshots »

    for (int i = 0; i < song.getNumControls(); ++i)
    {
        auto c = song.getControl (i);
        if (c.getKind() == ControlEvent::Kind::snapshot && ! snapshotsHere)
            continue;

        auto tag = controlTag (song, c, timeline);

        auto colour = c.getKind() == ControlEvent::Kind::tempo   ? juce::Colour (0xffffb74d)
                    : c.getKind() == ControlEvent::Kind::timeSig ? juce::Colour (0xff4fc3f7)
                                                                 : juce::Colour (0xff81c784);

        g.setColour (colour);
        g.fillRect (tag.getX(), (float) area.getY(), 2.0f, (float) area.getHeight());

        g.setColour (colour.withAlpha (0.85f));
        g.fillRoundedRectangle (tag, 3.0f);

        if (c.getId() == selectedControlId)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (tag, 3.0f, 1.5f);
        }

        g.setColour (juce::Colours::black);
        g.drawText (controlLabel (c), tag.reduced (6.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    // Après la fin de la chanson
    auto endX = beatToX (song.getLengthInBeats());
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float> (endX, (float) area.getY(), juce::jmax (0.0f, (float) area.getRight() - endX),
                                        (float) area.getHeight()));
}

void TimelineView::showControlCreateMenu (double beat)
{
    auto song = currentSong();
    if (! song.isValid() || beat >= song.getLengthInBeats())
        return;

    auto timeline = song.getTimeline();
    auto bb = timeline.beatToBarBeat (juce::jmax (0.0, beat));

    // Une signature tombe en début de mesure : la plus proche (jamais la 1re, réglée par la chanson).
    auto nearestBar = juce::jmax (1, beat - timeline.barToBeat (bb.bar) < timeline.barToBeat (bb.bar + 1) - beat
                                         ? bb.bar : bb.bar + 1);
    auto songId = song.getId();
    auto mouse = juce::Desktop::getMousePosition();
    juce::Rectangle<int> screenArea (mouse.x - 4, mouse.y - 4, 8, 8);

    juce::PopupMenu menu;

    menu.addItem (ui::text ("Changement de tempo ici"), [this, songId, bb, beat, screenArea]
    {
        auto s = show().getSongById (songId);
        beginEdit();
        auto c = s.addTempoControl (bb.bar, bb.beat, s.getTempoAt (beat), false);
        selectedControlId = c.getId();
        openControlEditor (c.getId(), screenArea);
    });

    menu.addItem (ui::text ("Changement de signature (mesure ") + juce::String (nearestBar + 1) + ")",
                  nearestBar < song.getLengthBars(), false, [this, songId, nearestBar, screenArea]
    {
        auto s = show().getSongById (songId);
        auto current = s.getTimeline().timeSigAtBar (nearestBar);
        beginEdit();
        auto c = s.addTimeSigControl (nearestBar, current.numerator, current.denominator);
        selectedControlId = c.getId();
        openControlEditor (c.getId(), screenArea);
    });

    juce::PopupMenu snapshots;

    if (show().getNumSnapshots() == 0)
        snapshots.addItem (ui::text ("Aucun snapshot : capturez-en dans l'onglet Rack"), false, false, [] {});

    for (int i = 0; i < show().getNumSnapshots(); ++i)
    {
        auto snapshotId = show().getSnapshot (i).getId();
        snapshots.addItem (show().getSnapshot (i).getName(), [this, songId, bb, snapshotId]
        {
            beginEdit();
            selectedControlId = show().getSongById (songId).addSnapshotControl (bb.bar, bb.beat, snapshotId).getId();
        });
    }

    menu.addSubMenu (ui::text ("Appel de snapshot ici"), snapshots);
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::showControlMenu (const juce::String& controlId)
{
    auto songId = currentSong().getId();
    auto mouse = juce::Desktop::getMousePosition();
    juce::Rectangle<int> screenArea (mouse.x - 4, mouse.y - 4, 8, 8);

    juce::PopupMenu menu;
    menu.addItem (ui::text ("Modifier…"), [this, controlId, screenArea] { openControlEditor (controlId, screenArea); });
    menu.addItem (ui::text ("Supprimer"), [this, songId, controlId]
    {
        auto s = show().getSongById (songId);
        beginEdit();
        s.removeControl (s.getControlById (controlId));
        selectedControlId = {};
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// Ligne « Snapshots » : les appels de snapshot de la chanson (données de la piste de contrôle)
//==============================================================================
juce::String TimelineView::currentSnapshotName()
{
    auto index = engine.getCurrentSnapshot();
    return juce::isPositiveAndBelow (index, show().getNumSnapshots()) ? show().getSnapshot (index).getName()
                                                                      : ui::text ("—");
}

juce::Rectangle<float> TimelineView::snapshotTag (const ControlEvent& c, double beat, float top)
{
    auto index = show().indexOfSnapshot (c.getSnapshotId());
    auto name = index >= 0 ? show().getSnapshot (index).getName() : juce::String ("?");
    auto width = 22.0f + 7.0f * (float) name.length();
    return { beatToX (beat), top + 8.0f, width, 22.0f };
}

juce::String TimelineView::snapshotCallAt (const Song& song, float top, juce::Point<float> p)
{
    auto timeline = song.getTimeline();

    for (int i = song.getNumControls(); --i >= 0;)
    {
        auto c = song.getControl (i);
        if (c.getKind() != ControlEvent::Kind::snapshot)
            continue;

        auto beat = song.getControlBeat (c, timeline);
        auto x = beatToX (beat);

        // Sur l'étiquette, ou près du trait vertical
        if (snapshotTag (c, beat, top).expanded (3.0f, 0.0f).contains (p)
             || (std::abs (p.x - x) <= 4.0f && p.y >= top && p.y < top + (float) automationHeight))
            return c.getId();
    }

    return {};
}

void TimelineView::paintSnapshotLane (juce::Graphics& g, const Song& song, const AutomationLane& lane, float top)
{
    auto area = getLaneArea().toFloat();
    auto alpha = lane.isEnabled() ? 1.0f : 0.35f;
    auto timeline = song.getTimeline();
    auto bottom = top + (float) automationHeight;

    // Appels triés par position
    std::vector<std::pair<double, ControlEvent>> calls;
    for (int i = 0; i < song.getNumControls(); ++i)
        if (auto c = song.getControl (i); c.getKind() == ControlEvent::Kind::snapshot)
            calls.push_back ({ song.getControlBeat (c, timeline), c });

    std::stable_sort (calls.begin(), calls.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    if (calls.empty())
    {
        g.setColour (findColour (juce::Label::textColourId).withAlpha (0.4f));
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText (ui::text ("Double-clic (ou clic droit) pour poser un appel de snapshot"),
                    juce::Rectangle<float> (area.getX() + 10.0f, top, 400.0f, (float) automationHeight),
                    juce::Justification::centredLeft);
        return;
    }

    auto endX = beatToX (song.getLengthInBeats());
    g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));

    for (size_t k = 0; k < calls.size(); ++k)
    {
        auto& [beat, c] = calls[k];
        auto x = beatToX (beat);
        auto nextX = k + 1 < calls.size() ? beatToX (calls[k + 1].first) : endX;

        // Zone où ce snapshot est en vigueur (une bande sur deux un peu plus claire)
        g.setColour (snapshotColour.withAlpha ((k % 2 == 0 ? 0.10f : 0.05f) * alpha));
        g.fillRect (juce::Rectangle<float> (x, top, juce::jmax (0.0f, nextX - x), (float) automationHeight - 1.0f));

        g.setColour (snapshotColour.withAlpha (alpha));
        g.fillRect (x, top, 2.0f, (float) automationHeight - 1.0f);

        auto tag = snapshotTag (c, beat, top);
        g.setColour (snapshotColour.withAlpha (0.85f * alpha));
        g.fillRoundedRectangle (tag, 3.0f);

        if (c.getId() == selectedControlId)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (tag, 3.0f, 1.5f);
        }

        auto index = show().indexOfSnapshot (c.getSnapshotId());
        g.setColour (juce::Colours::black);
        g.drawText (ui::text ("◆ ") + (index >= 0 ? show().getSnapshot (index).getName() : juce::String ("?")),
                    tag.reduced (6.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    // Après la fin de la chanson
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float> (endX, top, juce::jmax (0.0f, area.getRight() - endX), bottom - top));
}

bool TimelineView::snapshotLaneMouseDown (const juce::MouseEvent& e, const Song& song, const AutomationLane& lane, float top)
{
    selectedEventId = {};
    auto id = snapshotCallAt (song, top, e.position);
    selectedControlId = id;
    repaint();

    if (e.mods.isPopupMenu())
    {
        if (id.isNotEmpty())
            showControlMenu (id);
        else
            showSnapshotCallMenu (snapBeat (song, xToBeat (e.position.x), e.mods), lane.getId());

        return true;
    }

    if (id.isNotEmpty())
    {
        dragMode = DragMode::control;   // même glisser que sur la piste de contrôle
        beginEdit();                    // tout le déplacement = une seule étape d'annulation
    }

    return true;
}

void TimelineView::showSnapshotCallMenu (double beat, const juce::String& laneId)
{
    auto song = currentSong();
    if (! song.isValid())
        return;

    auto songId = song.getId();
    auto inSong = beat < song.getLengthInBeats();
    auto bb = song.getTimeline().beatToBarBeat (juce::jmax (0.0, beat));

    juce::PopupMenu menu;
    menu.addSectionHeader (ui::text ("Appel de snapshot ici (mesure ") + juce::String (bb.bar + 1) + ")");

    if (show().getNumSnapshots() == 0)
        menu.addItem (ui::text ("Aucun snapshot : capturez-en dans l'onglet Rack"), false, false, [] {});

    for (int i = 0; i < show().getNumSnapshots(); ++i)
    {
        auto snapshotId = show().getSnapshot (i).getId();
        menu.addItem (show().getSnapshot (i).getName(), inSong, false, [this, songId, bb, snapshotId]
        {
            beginEdit();
            selectedControlId = show().getSongById (songId).addSnapshotControl (bb.bar, bb.beat, snapshotId).getId();
            repaint();
        });
    }

    if (laneId.isNotEmpty())
    {
        menu.addSeparator();
        menu.addItem (ui::text ("Options de la ligne…"), [this, laneId] { showAutomationLaneMenu (laneId); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::openControlEditor (const juce::String& controlId, juce::Rectangle<int> screenArea)
{
    auto song = currentSong();
    if (! song.getControlById (controlId).isValid())
        return;

    juce::CallOutBox::launchAsynchronously (std::make_unique<ControlEditorView> (engine, song.getId(), controlId),
                                            screenArea, nullptr);
}

void TimelineView::paintRuler (juce::Graphics& g, const Song& song)
{
    auto ruler = getRulerArea();
    auto text  = findColour (juce::Label::textColourId);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (ruler);
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).darker (0.2f));
    g.fillRect (ruler);

    auto timeline = song.getTimeline();
    auto songEnd  = song.getLengthInBeats();

    // --- Parties --------------------------------------------------------------
    auto partsStrip = ruler.removeFromTop (partsStripHeight).toFloat();

    for (int i = 0; i < song.getNumParts(); ++i)
    {
        auto part   = song.getPart (i);
        auto start  = timeline.barToBeat (part.getBar());
        auto end    = i + 1 < song.getNumParts() ? timeline.barToBeat (song.getPart (i + 1).getBar()) : songEnd;
        auto x1     = beatToX (start), x2 = beatToX (end);

        juce::Rectangle<float> r (x1, partsStrip.getY() + 1.0f, x2 - x1 - 1.0f, partsStrip.getHeight() - 2.0f);
        g.setColour (partColour (i).withAlpha (0.75f));
        g.fillRoundedRectangle (r, 3.0f);

        juce::String label = part.getName();
        if (part.hasTempo())   label << "   " << juce::String (part.getTempo(), 1) << " BPM";
        if (part.hasTimeSig()) label << "   " << part.getNumerator() << "/" << part.getDenominator();

        if (auto snapIndex = show().indexOfSnapshot (part.getSnapshotId()); snapIndex >= 0)
            label << ui::text ("   ◆ ") << show().getSnapshot (snapIndex).getName();

        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
        g.drawText (label, r.reduced (6.0f, 0.0f), juce::Justification::centredLeft, true);
    }

    // --- Mesures et temps ---------------------------------------------------
    auto barsStrip = ruler.toFloat();
    auto barWidth  = (float) (timeline.beatsPerBarAt (0) * pixelsPerBeat);
    auto labelEvery = juce::jmax (1, (int) std::ceil (36.0f / juce::jmax (1.0f, barWidth)));

    g.setFont (juce::Font (juce::FontOptions (12.0f)));

    for (int bar = 0; bar <= song.getLengthBars(); ++bar)
    {
        auto beat = timeline.barToBeat (bar);
        auto x = beatToX (beat);

        if (x > barsStrip.getRight())
            break;

        g.setColour (text.withAlpha (0.5f));
        g.fillRect (x, barsStrip.getY(), 1.0f, barsStrip.getHeight());

        if (bar % labelEvery == 0 && bar < song.getLengthBars())
        {
            g.setColour (text.withAlpha (0.85f));
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, barsStrip.getY(), 40.0f, barsStrip.getHeight()),
                        juce::Justification::centredLeft);
        }

        // Graduations des pulsations (noires en x/4, croches en x/8)
        if (pixelsPerBeat >= 10.0 && bar < song.getLengthBars())
        {
            auto sig = timeline.timeSigAtBar (bar);
            g.setColour (text.withAlpha (0.25f));

            for (int p = 1; p < sig.numerator; ++p)
                g.fillRect (beatToX (beat + p * musical::pulseLength (sig)), barsStrip.getBottom() - 6.0f, 1.0f, 6.0f);
        }
    }

    // Après la fin de la chanson
    auto endX = beatToX (songEnd);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float> (endX, (float) getRulerArea().getY(), juce::jmax (0.0f, (float) getWidth() - endX),
                                        (float) getRulerArea().getHeight()));
}

void TimelineView::paintLanes (juce::Graphics& g, const Song& song)
{
    auto lane = getLaneArea();
    auto bg   = findColour (juce::ResizableWindow::backgroundColourId);
    auto text = findColour (juce::Label::textColourId);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (lane);

    // Fond des pistes
    for (int i = 0; i < numTracks(); ++i)
    {
        auto y = trackTop (i);
        auto selected = trackAt (i).getId() == selectedTrackId;
        g.setColour ((i % 2 == 0 ? bg.darker (0.05f) : bg.darker (0.1f)).brighter (selected ? 0.06f : 0.0f));
        g.fillRect ((float) lane.getX(), y, (float) lane.getWidth(), (float) trackHeight);
        g.setColour (text.withAlpha (0.08f));
        g.fillRect ((float) lane.getX(), y + (float) trackHeight - 1.0f, (float) lane.getWidth(), 1.0f);
    }

    // Grille : mesures, temps, débuts de parties
    auto timeline = song.getTimeline();

    for (int bar = 0; bar <= song.getLengthBars(); ++bar)
    {
        auto beat = timeline.barToBeat (bar);
        auto x = beatToX (beat);

        if (x > (float) lane.getRight())
            break;

        g.setColour (text.withAlpha (0.14f));
        g.fillRect (x, (float) lane.getY(), 1.0f, (float) lane.getHeight());

        if (pixelsPerBeat >= 10.0 && bar < song.getLengthBars())
        {
            auto sig = timeline.timeSigAtBar (bar);
            g.setColour (text.withAlpha (0.05f));

            for (int p = 1; p < sig.numerator; ++p)
                g.fillRect (beatToX (beat + p * musical::pulseLength (sig)), (float) lane.getY(), 1.0f, (float) lane.getHeight());
        }
    }

    for (int i = 0; i < song.getNumParts(); ++i)
    {
        g.setColour (partColour (i).withAlpha (0.6f));
        g.fillRect (beatToX (timeline.barToBeat (song.getPart (i).getBar())), (float) lane.getY(), 2.0f, (float) lane.getHeight());
    }

    // Événements
    for (int i = 0; i < song.getNumEvents(); ++i)
    {
        auto event = song.getEvent (i);
        if (trackIndexOf (event.getTrackId()) >= 0)
            paintEvent (g, song, event);
    }

    for (int i = 0; i < song.getNumMidiClips(); ++i)
    {
        auto clip = song.getMidiClip (i);
        if (isMidiTrack (clip.getTrackId()))
            paintMidiClip (g, song, clip);
    }

    paintAutomation (g, song);

    // Prises en cours : du début de la prise à la tête de lecture
    auto info = engine.getPlayheadInfo();
    if (info.songIndex == show().indexOfSong (song))
        for (auto& recording : engine.getActiveRecordings())
        {
            auto index = trackIndexOf (recording.trackId);
            if (index < 0)
                continue;

            auto x1 = beatToX (recording.startBeat), x2 = beatToX (info.beatInSong);
            auto r = juce::Rectangle<float> (x1, trackTop (index) + 2.0f, juce::jmax (2.0f, x2 - x1), (float) trackHeight - 4.0f);
            g.setColour (ui::theme::palette().arm.withAlpha (0.35f));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (ui::theme::palette().stop);
            g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.5f);
            g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
            g.drawText ("REC", r.reduced (8.0f, 2.0f).withHeight (14.0f), juce::Justification::centredLeft);
        }

    // Après la fin de la chanson
    auto endX = beatToX (song.getLengthInBeats());
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float> (endX, (float) lane.getY(), juce::jmax (0.0f, (float) lane.getRight() - endX),
                                        (float) lane.getHeight()));

    // Indicateur de dépôt de fichiers
    if (dropX >= 0.0f)
    {
        g.setColour (playheadColour.withAlpha (0.8f));
        g.fillRect (dropX - 1.0f, (float) lane.getY(), 2.0f, (float) lane.getHeight());
    }

    if (numTracks() == 0)
    {
        g.setColour (text.withAlpha (0.5f));
        g.drawText (ui::text ("Aucune piste : cliquez sur « + Piste » ou déposez des fichiers audio / MIDI ici."),
                    lane, juce::Justification::centred);
    }
}

void TimelineView::paintEvent (juce::Graphics& g, const Song& song, const AudioEvent& event)
{
    auto geo = geometryOf (song, event);
    auto r = geo.bounds;

    if (! r.intersects (g.getClipBounds().toFloat()))   // hors de la zone redessinée (tête de lecture…)
        return;

    auto selected = event.getId() == selectedEventId;
    auto missing  = isMissing (event.getFile());
    auto base     = missing ? missingColour : eventColour;
    auto outline  = selected ? juce::Colours::white : base.brighter (0.4f);

    g.setColour (base.withAlpha (selected ? 0.5f : 0.35f));
    g.fillRoundedRectangle (r, 4.0f);

    // Forme d'onde
    if (! missing)
    {
        g.setColour (base.brighter (0.8f).withAlpha (0.9f));
        paintWaveform (g, song, event, r.withTrimmedTop (16.0f).reduced (1.0f, 2.0f));
    }

    // Fondus : zone assombrie et ligne
    if (geo.fadeInX > r.getX() + 1.0f)
    {
        juce::Path p;
        p.startNewSubPath (r.getX(), r.getY());
        p.lineTo (geo.fadeInX, r.getY());
        p.lineTo (r.getX(), r.getBottom());
        p.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillPath (p);
        g.setColour (outline.withAlpha (0.8f));
        g.drawLine (r.getX(), r.getBottom(), geo.fadeInX, r.getY(), 1.5f);
    }

    if (geo.fadeOutX < r.getRight() - 1.0f)
    {
        juce::Path p;
        p.startNewSubPath (r.getRight(), r.getY());
        p.lineTo (geo.fadeOutX, r.getY());
        p.lineTo (r.getRight(), r.getBottom());
        p.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillPath (p);
        g.setColour (outline.withAlpha (0.8f));
        g.drawLine (geo.fadeOutX, r.getY(), r.getRight(), r.getBottom(), 1.5f);
    }

    // Partie qui dépasse la fin de la chanson (ne sera pas jouée)
    if (geo.songEndX < r.getRight())
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmax (r.getX(), geo.songEndX), r.getY(),
                                                                r.getRight(), r.getBottom()));
    }

    // Contour, nom, gain
    g.setColour (outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, selected ? 2.0f : 1.0f);

    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    auto title = event.getName() + (missing ? ui::text ("  (fichier introuvable)") : juce::String());
    g.drawText (title, r.withHeight (16.0f).reduced (10.0f, 0.0f), juce::Justification::centredLeft, true);

    if (r.getWidth() > 40.0f)
    {
        // Poignées : fondu d'entrée, gain, fondu de sortie
        auto handle = [&g] (float x, float y)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (juce::Rectangle<float> (x - 4.0f, y, 8.0f, 8.0f));
        };

        handle (juce::jlimit (r.getX() + 4.0f, r.getRight() - 4.0f, geo.fadeInX), r.getY());
        handle (juce::jlimit (r.getX() + 4.0f, r.getRight() - 4.0f, geo.fadeOutX), r.getY());

        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.fillEllipse (r.getCentreX() - 5.0f, r.getY() + 1.0f, 10.0f, 10.0f);

        if (std::abs (event.getGainDb()) > 0.05)
        {
            auto gainText = (event.getGainDb() > 0 ? "+" : "") + juce::String (event.getGainDb(), 1) + " dB";
            g.drawText (gainText, juce::Rectangle<float> (r.getCentreX() + 8.0f, r.getY(), 70.0f, 14.0f),
                        juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
// Clips MIDI
//==============================================================================
bool TimelineView::isMidiTrack (const juce::String& trackId)
{
    auto track = show().getTrackById (trackId);
    return track.isValid() && track.isMidi();
}

juce::Rectangle<float> TimelineView::midiClipBounds (const Song&, const MidiClip& clip)
{
    auto x1 = beatToX (clip.getStartBeat());
    auto x2 = beatToX (clip.getStartBeat() + clip.getLengthBeats());
    auto y  = trackTop (trackIndexOf (clip.getTrackId())) + 2.0f;
    return { x1, y, juce::jmax (4.0f, x2 - x1), (float) trackHeight - 4.0f };
}

const midi::Content& TimelineView::contentOf (const MidiClip& clip)
{
    auto& entry = clipContents[clip.getId()];
    auto data = clip.getData();

    if (entry.first != data || (data.isEmpty() && ! entry.second.notes.empty()))
        entry = { data, midi::Content::fromString (data) };

    return entry.second;
}

void TimelineView::paintMidiClip (juce::Graphics& g, const Song& song, const MidiClip& clip)
{
    auto r = midiClipBounds (song, clip);
    if (! r.intersects (g.getClipBounds().toFloat()))
        return;

    auto selected = clip.getId() == selectedEventId;
    auto outline = selected ? juce::Colours::white : midiColour.brighter (0.4f);

    g.setColour (midiColour.withAlpha (selected ? 0.5f : 0.35f));
    g.fillRoundedRectangle (r, 4.0f);

    // Aperçu des notes : hauteurs ramenées à la plage utilisée par le clip
    auto& content = contentOf (clip);
    auto notesArea = r.withTrimmedTop (16.0f).reduced (2.0f, 4.0f);

    if (! content.notes.empty() && notesArea.getHeight() > 4.0f)
    {
        int low = 127, high = 0;
        for (auto& n : content.notes)
        {
            low = juce::jmin (low, n.pitch);
            high = juce::jmax (high, n.pitch);
        }

        auto range = (float) juce::jmax (12, high - low + 1);
        auto rowHeight = juce::jlimit (1.5f, 4.0f, notesArea.getHeight() / range);
        auto centreOffset = (range - (float) (high - low + 1)) * 0.5f;

        g.setColour (juce::Colours::white.withAlpha (0.85f));
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.toNearestInt());

        for (auto& n : content.notes)
        {
            if (n.beat >= clip.getLengthBeats())
                continue;

            auto x1 = beatToX (clip.getStartBeat() + n.beat);
            auto x2 = beatToX (clip.getStartBeat() + juce::jmin (n.beat + n.length, clip.getLengthBeats()));
            auto y = notesArea.getBottom() - ((float) (n.pitch - low) + centreOffset + 1.0f) * (notesArea.getHeight() / range);
            g.fillRect (x1, y, juce::jmax (1.0f, x2 - x1 - 0.5f), rowHeight);
        }
    }

    // Repères des CC / PC en bas du clip
    if (! content.controls.empty())
    {
        g.setColour (juce::Colour (0xffffb74d).withAlpha (0.8f));
        for (auto& c : content.controls)
            if (c.beat < clip.getLengthBeats())
                g.fillRect (beatToX (clip.getStartBeat() + c.beat), r.getBottom() - 5.0f, 1.5f, 4.0f);
    }

    // Partie qui dépasse la fin de la chanson
    auto songEndX = beatToX (song.getLengthInBeats());
    if (songEndX < r.getRight())
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmax (r.getX(), songEndX), r.getY(), r.getRight(), r.getBottom()));
    }

    g.setColour (outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, selected ? 2.0f : 1.0f);

    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.drawText (clip.getName(), r.withHeight (16.0f).reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
}

void TimelineView::showAddTrackMenu()
{
    juce::PopupMenu menu;

    menu.addItem (ui::text ("Piste audio"), [this]
    {
        beginEdit();
        selectTrack (show().addTrack (currentSong(), "Audio " + juce::String (numTracks() + 1)).getId());
    });

    menu.addItem (ui::text ("Piste MIDI"), [this]
    {
        beginEdit();
        selectTrack (show().addTrack (currentSong(), "MIDI " + juce::String (numTracks() + 1), true).getId());
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addTrackButton));
}

void TimelineView::addMidiClipAt (double beat, const juce::String& trackId)
{
    auto song = currentSong();
    if (! song.isValid() || ! isMidiTrack (trackId))
        return;

    if (beat >= song.getLengthInBeats())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, app::name(),
            ui::text ("Cette position est après la fin de la chanson. Allongez la chanson dans l'onglet Show."));
        return;
    }

    // Une mesure, à partir du début de la mesure cliquée
    auto timeline = song.getTimeline();
    auto bar = timeline.beatToBarBeat (juce::jmax (0.0, beat)).bar;

    beginEdit();
    auto clip = song.addMidiClip (trackId, timeline.barToBeat (bar), timeline.beatsPerBarAt (bar),
                                  show().getTrackById (trackId).getName());
    selectedEventId = clip.getId();
    selectedTrackId = trackId;
    openMidiEditor (clip.getId());
}

void TimelineView::openMidiEditor (const juce::String& clipId)
{
    auto song = currentSong();
    if (! song.getMidiClipById (clipId).isValid())
        return;

    if (midiEditorWindow == nullptr)
    {
        midiEditorWindow = std::make_unique<MidiEditorWindow> (engine, song.getId(), clipId);
        midiEditorWindow->onClose = [this]
        {
            // Différé : la fenêtre est détruite en dehors de son propre rappel.
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<TimelineView> (this)]
            {
                if (safe != nullptr)
                    safe->midiEditorWindow = nullptr;
            });
        };
    }
    else if (midiEditorWindow->getClipId() != clipId)
    {
        midiEditorWindow->showClip (song.getId(), clipId);
    }

    midiEditorWindow->setVisible (true);
    midiEditorWindow->toFront (true);
}

void TimelineView::renameMidiClip (const juce::String& clipId)
{
    auto clip = currentSong().getMidiClipById (clipId);
    if (! clip.isValid())
        return;

    auto songId = currentSong().getId();
    ui::askForText (nameDialog, ui::text ("Renommer le clip"), clip.getName(), [this, songId, clipId] (const juce::String& newName)
    {
        if (auto c = show().getSongById (songId).getMidiClipById (clipId); c.isValid())
        {
            beginEdit();
            c.setName (newName);
        }
    });
}

void TimelineView::showMidiClipMenu (const juce::String& clipId)
{
    auto songId = currentSong().getId();

    juce::PopupMenu menu;
    menu.addItem (ui::text ("Éditer…"), [this, clipId] { openMidiEditor (clipId); });
    menu.addItem (ui::text ("Renommer…"), [this, clipId] { renameMidiClip (clipId); });
    menu.addItem (ui::text ("Dupliquer"), [this, songId, clipId]
    {
        auto song = show().getSongById (songId);
        if (auto clip = song.getMidiClipById (clipId); clip.isValid())
        {
            beginEdit();
            selectedEventId = song.duplicateMidiClip (clip, clip.getStartBeat() + clip.getLengthBeats()).getId();
        }
    });
    menu.addSeparator();
    menu.addItem (ui::text ("Supprimer le clip"), [this] { deleteSelectedEvent(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// Automation
//==============================================================================
float TimelineView::automationTop (int laneIndex)
{
    return (float) getLaneArea().getY() + (float) (numTracks() * trackHeight + laneIndex * automationHeight) - scrollY;
}

int TimelineView::automationIndexAt (float y)
{
    auto song = currentSong();
    if (! song.isValid() || y < (float) getLaneArea().getY())
        return -1;

    auto index = (int) std::floor ((y - automationTop (0)) / (float) automationHeight);
    return y >= automationTop (0) && juce::isPositiveAndBelow (index, song.getNumAutomationLanes()) ? index : -1;
}

float TimelineView::contentHeight()
{
    auto song = currentSong();
    return (float) (numTracks() * trackHeight
                      + (song.isValid() ? song.getNumAutomationLanes() : 0) * automationHeight);
}

float TimelineView::automationValueToY (int laneIndex, float value)
{
    auto top = automationTop (laneIndex) + 8.0f;
    auto bottom = automationTop (laneIndex) + (float) automationHeight - 8.0f;
    return bottom - (bottom - top) * juce::jlimit (0.0f, 1.0f, value);
}

float TimelineView::automationYToValue (int laneIndex, float y)
{
    auto top = automationTop (laneIndex) + 8.0f;
    auto bottom = automationTop (laneIndex) + (float) automationHeight - 8.0f;
    return juce::jlimit (0.0f, 1.0f, (bottom - y) / juce::jmax (1.0f, bottom - top));
}

int TimelineView::automationPointAt (int laneIndex, const std::vector<automation::Point>& points, juce::Point<float> p)
{
    int best = -1;
    auto bestDistance = 7.0f;

    for (int i = 0; i < (int) points.size(); ++i)
    {
        auto& point = points[(size_t) i];
        auto distance = p.getDistanceFrom ({ beatToX (point.beat), automationValueToY (laneIndex, point.value) });

        if (distance <= bestDistance)
        {
            best = i;
            bestDistance = distance;
        }
    }

    return best;
}

juce::String TimelineView::nodeTitle (const RackNode& node)
{
    if (node.getType() == rack::track)
    {
        auto track = show().getTrackById (node.getTrackId());
        return ui::text (track.isMidi() ? "Piste MIDI · " : "Piste · ") + track.getName();
    }

    return node.getName();
}

juce::AudioProcessorParameter* TimelineView::automationParameter (const AutomationLane& lane)
{
    return engine.findParameter (lane.getNodeId(), lane.getParamId());
}

juce::String TimelineView::automationTitle (const AutomationLane& lane)
{
    if (lane.isSnapshotLane())
        return ui::text ("◆ Appels de snapshot");

    auto node = show().getRackNodeById (lane.getNodeId());
    auto* parameter = automationParameter (lane);

    return (node.isValid() ? nodeTitle (node) : juce::String ("?")) + ui::text (" · ")
             + (parameter != nullptr ? engine.getParameterDisplayName (lane.getNodeId(), *parameter) : lane.getParamId());
}

void TimelineView::paintAutomation (juce::Graphics& g, const Song& song)
{
    auto lane = getLaneArea().toFloat();
    auto text = findColour (juce::Label::textColourId);

    for (int i = 0; i < song.getNumAutomationLanes(); ++i)
    {
        auto top = automationTop (i);
        if (top > lane.getBottom() || top + (float) automationHeight < lane.getY())
            continue;

        auto automationLane = song.getAutomationLane (i);
        auto enabled = automationLane.isEnabled();
        auto colour = automationColour.withAlpha (enabled ? 1.0f : 0.35f);

        g.setColour (juce::Colours::black.withAlpha (0.18f));
        g.fillRect (lane.getX(), top, lane.getWidth(), (float) automationHeight);
        g.setColour (text.withAlpha (0.08f));
        g.fillRect (lane.getX(), top + (float) automationHeight - 1.0f, lane.getWidth(), 1.0f);

        if (automationLane.isSnapshotLane())
        {
            paintSnapshotLane (g, song, automationLane, top);
            continue;
        }

        auto points = automationLane.getPoints();

        if (points.empty())
        {
            g.setColour (text.withAlpha (0.4f));
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText (ui::text ("Double-clic pour ajouter un point"),
                        juce::Rectangle<float> (lane.getX() + 10.0f, top, 300.0f, (float) automationHeight),
                        juce::Justification::centredLeft);
            continue;
        }

        // Courbe : valeur tenue avant le premier et après le dernier point
        juce::Path path;
        path.startNewSubPath (lane.getX(), automationValueToY (i, points.front().value));

        for (auto& point : points)
            path.lineTo (beatToX (point.beat), automationValueToY (i, point.value));

        path.lineTo (lane.getRight(), automationValueToY (i, points.back().value));

        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (1.8f));

        for (int k = 0; k < (int) points.size(); ++k)
        {
            auto& point = points[(size_t) k];
            auto x = beatToX (point.beat), y = automationValueToY (i, point.value);
            auto dragged = dragMode == DragMode::automationPoint && automationLane.getId() == dragLaneId && k == dragPoint;

            g.setColour (dragged ? juce::Colours::white : colour);
            g.fillEllipse (x - 4.0f, y - 4.0f, 9.0f, 9.0f);

            if (dragged)
                if (auto* parameter = automationParameter (automationLane))
                {
                    g.setFont (juce::Font (juce::FontOptions (12.0f)));
                    g.drawText ((parameter->getText (point.value, 32) + " " + parameter->getLabel()).trim(),
                                juce::Rectangle<float> (x + 8.0f, juce::jlimit (top, top + (float) automationHeight - 16.0f, y - 18.0f), 140.0f, 16.0f),
                                juce::Justification::centredLeft);
                }
        }
    }
}

bool TimelineView::automationMouseDown (const juce::MouseEvent& e)
{
    auto song = currentSong();
    auto index = getLaneArea().contains (e.getPosition()) ? automationIndexAt (e.position.y) : -1;

    if (! song.isValid() || index < 0)
        return false;

    auto lane = song.getAutomationLane (index);

    if (lane.isSnapshotLane())
        return snapshotLaneMouseDown (e, song, lane, automationTop (index));

    auto points = lane.getPoints();
    auto point = automationPointAt (index, points, e.position);
    selectedEventId = {};

    if (e.mods.isPopupMenu())
    {
        if (point >= 0)
        {
            beginEdit();
            points.erase (points.begin() + point);
            lane.setPoints (points);
        }
        else
        {
            showAutomationLaneMenu (lane.getId());
        }
        return true;
    }

    if (point >= 0)
    {
        dragMode   = DragMode::automationPoint;
        dragLaneId = lane.getId();
        dragPoint  = point;
        dragPoints = points;
        beginEdit();   // tout le glisser = une seule étape d'annulation
        repaint();
    }

    return true;
}

bool TimelineView::automationDoubleClick (const juce::MouseEvent& e)
{
    auto song = currentSong();
    auto index = getLaneArea().contains (e.getPosition()) ? automationIndexAt (e.position.y) : -1;

    if (! song.isValid() || index < 0)
        return false;

    auto lane = song.getAutomationLane (index);

    if (lane.isSnapshotLane())
    {
        // Sur un appel : le modifier ; ailleurs : en poser un
        if (auto id = snapshotCallAt (song, automationTop (index), e.position); id.isNotEmpty())
        {
            auto mouse = e.getScreenPosition();
            openControlEditor (id, { mouse.x - 4, mouse.y - 4, 8, 8 });
        }
        else
        {
            showSnapshotCallMenu (snapBeat (song, xToBeat (e.position.x), e.mods), {});
        }

        dragMode = DragMode::none;
        return true;
    }

    auto points = lane.getPoints();
    dragMode = DragMode::none;

    if (auto point = automationPointAt (index, points, e.position); point >= 0)
    {
        askAutomationValue (lane.getId(), point);
        repaint();
        return true;
    }

    beginEdit();
    auto beat = juce::jlimit (0.0, song.getLengthInBeats(), snapBeat (song, xToBeat (e.position.x), e.mods));
    points.push_back ({ beat, automationYToValue (index, e.position.y) });
    lane.setPoints (points);
    return true;
}

/** Valeur d'un point saisie au clavier, dans l'unité du paramètre (en % si la node est absente). */
void TimelineView::askAutomationValue (const juce::String& laneId, int pointIndex)
{
    auto songId = currentSong().getId();
    auto lane = currentSong().getAutomationLaneById (laneId);
    auto points = lane.getPoints();

    if (! juce::isPositiveAndBelow (pointIndex, (int) points.size()))
        return;

    auto original = points[(size_t) pointIndex];
    auto* parameter = automationParameter (lane);
    auto textOf = [parameter] (float v)
    {
        return parameter != nullptr ? ui::parameterText::of (*parameter, v) : juce::String (v * 100.0f, 1) + " %";
    };

    ui::askForValues (nameDialog, automationTitle (lane),
                      ui::text ("De ") + textOf (0.0f) + ui::text (" à ") + textOf (1.0f),
                      { { ui::text ("Valeur"), textOf (original.value) } },
                      [this, songId, laneId, pointIndex, original] (const juce::StringArray& values)
    {
        // La boîte est modale, mais une macro ou une annulation a pu changer la courbe
        auto l = show().getSongById (songId).getAutomationLaneById (laneId);
        auto current = l.isValid() ? l.getPoints() : std::vector<automation::Point>();

        if (! juce::isPositiveAndBelow (pointIndex, (int) current.size())
             || ! juce::exactlyEqual (current[(size_t) pointIndex].beat, original.beat))
            return true;

        auto value = -1.0f;

        if (auto* p = automationParameter (l))
            value = ui::parameterText::find (*p, values[0]);
        else if (double percent = 0.0; ui::parameterText::parseNumber (values[0], percent))
            value = juce::jlimit (0.0f, 1.0f, (float) (percent / 100.0));

        if (value < 0.0f)
            return false;

        current[(size_t) pointIndex].value = value;
        beginEdit();
        l.setPoints (current);
        return true;
    });
}

void TimelineView::addAutomationLane (const juce::String& nodeId, const juce::String& paramId)
{
    auto song = currentSong();
    if (! song.isValid())
        return;

    if (song.findAutomationLane (nodeId, paramId).isValid())
        return;   // déjà automatisé dans cette chanson

    beginEdit();
    auto lane = song.addAutomationLane (nodeId, paramId);

    // Premier point : la valeur actuelle, au début de la chanson (une ligne plate à modeler).
    if (auto* parameter = lane.isSnapshotLane() ? nullptr : automationParameter (lane))
        lane.setPoints ({ { 0.0, parameter->getValue() } });

    // La nouvelle ligne est en bas : on y descend.
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<TimelineView> (this)]
    {
        if (safe != nullptr)
        {
            safe->scrollY = safe->contentHeight();
            safe->clampScroll();
            safe->layoutHeaders();
            safe->repaint();
        }
    });
}

void TimelineView::showAddAutomationMenu()
{
    auto song = currentSong();
    if (! song.isValid())
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader (ui::text ("Automation dans « ") + song.getName() + ui::text (" »"));

    // Ligne dédiée aux appels de snapshot
    {
        auto exists = song.getSnapshotLane().isValid();
        menu.addItem (ui::text ("◆ Appels de snapshot"), ! exists, exists, [this]
        {
            addAutomationLane (automation::snapshotLaneNode, automation::snapshotLaneParam);
        });
        menu.addSeparator();
    }

    for (int n = 0; n < show().getNumRackNodes(); ++n)
    {
        auto node = show().getRackNode (n);
        auto nodeId = node.getId();

        if (node.getType() == rack::track && ! song.getTrackById (node.getTrackId()).isValid())
            continue;   // piste d'une autre chanson

        auto params = engine.getParameters (nodeId);

        if (params.isEmpty())
            continue;

        juce::PopupMenu sub;

        // Plugin : le dernier paramètre manipulé dans son interface, en tête
        if (auto* touched = engine.getLastTouchedParameter (nodeId))
        {
            auto paramId = ShowEngine::getParameterId (*touched);
            sub.addItem (ui::text ("Dernier touché : ") + engine.getParameterDisplayName (nodeId, *touched),
                         ! song.findAutomationLane (nodeId, paramId).isValid(), false,
                         [this, nodeId, paramId] { addAutomationLane (nodeId, paramId); });
            sub.addSeparator();
        }

        for (auto* p : params)
        {
            auto paramId = ShowEngine::getParameterId (*p);
            auto exists = song.findAutomationLane (nodeId, paramId).isValid();

            sub.addItem (engine.getParameterDisplayName (nodeId, *p), ! exists, exists,
                         [this, nodeId, paramId] { addAutomationLane (nodeId, paramId); });
        }

        menu.addSubMenu (nodeTitle (node), sub);
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&automationButton));
}

void TimelineView::showAutomationLaneMenu (const juce::String& laneId)
{
    auto songId = currentSong().getId();

    juce::PopupMenu menu;

    if (currentSong().getAutomationLaneById (laneId).isSnapshotLane())
    {
        menu.addItem (ui::text ("Effacer tous les appels de snapshot de la chanson"), [this, songId]
        {
            auto song = show().getSongById (songId);
            beginEdit();

            for (int i = song.getNumControls(); --i >= 0;)
                if (auto c = song.getControl (i); c.getKind() == ControlEvent::Kind::snapshot)
                    song.removeControl (c);

            selectedControlId = {};
        });
        menu.addItem (ui::text ("Supprimer la ligne (les appels reviennent sur la piste de contrôle)"), [this, songId, laneId]
        {
            auto song = show().getSongById (songId);
            if (auto lane = song.getAutomationLaneById (laneId); lane.isValid())
            {
                beginEdit();
                song.removeAutomationLane (lane);
            }
        });
        menu.addSeparator();
        menu.addItem (ui::text ("Ajouter une automation..."), [this] { showAddAutomationMenu(); });
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
        return;
    }

    menu.addItem (ui::text ("Effacer les points"), [this, songId, laneId]
    {
        if (auto lane = show().getSongById (songId).getAutomationLaneById (laneId); lane.isValid())
        {
            beginEdit();
            lane.setPoints ({});
        }
    });
    menu.addItem (ui::text ("Supprimer la ligne d'automation"), [this, songId, laneId]
    {
        auto song = show().getSongById (songId);
        if (auto lane = song.getAutomationLaneById (laneId); lane.isValid())
        {
            beginEdit();
            song.removeAutomationLane (lane);
        }
    });
    menu.addSeparator();
    menu.addItem (ui::text ("Ajouter une automation..."), [this] { showAddAutomationMenu(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::paintWaveform (juce::Graphics& g, const Song& song, const AudioEvent& event,
                                  juce::Rectangle<float> area)
{
    auto* thumb = getThumbnail (event.getFile());
    if (thumb == nullptr || thumb->getTotalLength() <= 0.0)
        return;

    auto startSeconds = song.beatToSeconds (event.getStartBeat());
    auto endSeconds   = startSeconds + event.getLength();
    auto gain = (float) juce::jmin (8.0, juce::Decibels::decibelsToGain (event.getGainDb()));

    // L'audio est en secondes, l'affichage en temps : on découpe aux
    // changements de tempo pour que la forme d'onde reste alignée.
    std::vector<double> cuts { startSeconds };

    auto points = song.getTempoPoints();
    auto hasRamp = std::any_of (points.begin(), points.end(), [] (const musical::TempoPoint& p) { return p.ramp; });

    for (auto& point : points)
    {
        auto s = song.beatToSeconds (point.beat);
        if (s > startSeconds && s < endSeconds)
            cuts.push_back (s);
    }

    // Dans une rampe, temps et secondes ne sont plus proportionnels : on découpe à chaque temps.
    if (hasRamp)
    {
        auto firstBeat = std::ceil (event.getStartBeat());
        auto lastBeat  = song.secondsToBeat (endSeconds);

        for (auto b = firstBeat; b < lastBeat; b += 1.0)
            cuts.push_back (song.beatToSeconds (b));
    }

    std::sort (cuts.begin(), cuts.end());
    cuts.push_back (endSeconds);

    for (size_t i = 0; i + 1 < cuts.size(); ++i)
    {
        auto x1 = beatToX (song.secondsToBeat (cuts[i]));
        auto x2 = beatToX (song.secondsToBeat (cuts[i + 1]));

        // Seulement la partie à redessiner : la tête de lecture ne redessine qu'une bande étroite
        auto segment = juce::Rectangle<float>::leftTopRightBottom (x1, area.getY(), x2, area.getBottom())
                           .getIntersection (getLaneArea().toFloat())
                           .getIntersection (g.getClipBounds().toFloat().expanded (1.0f, 0.0f));

        if (segment.getWidth() < 1.0f)
            continue;

        // Portion visible du segment, en secondes dans le fichier
        auto visibleStart = song.beatToSeconds (xToBeat (segment.getX()));
        auto visibleEnd   = song.beatToSeconds (xToBeat (segment.getRight()));

        thumb->drawChannels (g, segment.toNearestInt(),
                             event.getOffset() + (visibleStart - startSeconds),
                             event.getOffset() + (visibleEnd - startSeconds),
                             gain);
    }
}

void TimelineView::paintPlayhead (juce::Graphics& g)
{
    if (lastPlayheadX < (float) headerWidth)
        return;

    g.setColour (playheadColour);
    g.fillRect (lastPlayheadX - 0.5f, (float) toolbarHeight, 2.0f,
                (float) (getHeight() - toolbarHeight - scrollBarHeight));
}

bool TimelineView::isMissing (const juce::File& file)
{
    auto key = file.getFullPathName();

    if (auto it = missingFiles.find (key); it != missingFiles.end())
        return it->second;

    return missingFiles[key] = ! file.existsAsFile();
}

juce::AudioThumbnail* TimelineView::getThumbnail (const juce::File& file)
{
    auto key = file.getFullPathName();

    if (auto it = thumbnails.find (key); it != thumbnails.end())
        return it->second.get();

    if (! file.existsAsFile())
        return nullptr;

    auto thumb = std::make_unique<juce::AudioThumbnail> (512, engine.getFormatManager(), thumbnailCache);
    thumb->setSource (new juce::FileInputSource (file));
    thumb->addChangeListener (this);   // repeint au fur et à mesure du calcul

    auto* raw = thumb.get();
    thumbnails[key] = std::move (thumb);
    return raw;
}

double TimelineView::getFileLength (const juce::File& file)
{
    auto key = file.getFullPathName();

    if (auto it = fileLengths.find (key); it != fileLengths.end())
        return it->second;

    auto length = engine.getAudioFileLength (file);
    fileLengths[key] = length;
    return length;
}

//==============================================================================
// Souris et clavier
//==============================================================================
void TimelineView::mouseMove (const juce::MouseEvent& e)
{
    switch (hitTestAt (e.position).mode)
    {
        case DragMode::trimStart:
        case DragMode::trimEnd:   setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
        case DragMode::fadeIn:
        case DragMode::fadeOut:   setMouseCursor (juce::MouseCursor::CrosshairCursor); break;
        case DragMode::gain:      setMouseCursor (juce::MouseCursor::UpDownResizeCursor); break;
        case DragMode::move:
        case DragMode::control:   setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
        case DragMode::playhead:  setMouseCursor (juce::MouseCursor::IBeamCursor); break;
        case DragMode::none:
        default:                  setMouseCursor (juce::MouseCursor::NormalCursor); break;
    }
}

void TimelineView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragMode = DragMode::none;

    auto song = currentSong();
    if (! song.isValid())
        return;

    auto hit = hitTestAt (e.position);

    // Piste de contrôle
    if (getControlArea().contains (e.getPosition()))
    {
        selectedControlId = hit.mode == DragMode::control ? hit.eventId : juce::String();
        repaint();

        if (e.mods.isPopupMenu())
        {
            if (hit.mode == DragMode::control)
                showControlMenu (hit.eventId);
            else
                showControlCreateMenu (snapBeat (song, xToBeat (e.position.x), e.mods));
        }
        else if (hit.mode == DragMode::control)
        {
            dragMode = DragMode::control;
            beginEdit();   // tout le déplacement = une seule étape d'annulation
        }

        return;
    }

    selectedControlId = {};

    if (automationMouseDown (e))
        return;

    if (e.mods.isPopupMenu())
    {
        if (hit.eventId.isNotEmpty())
        {
            selectedEventId = hit.eventId;
            repaint();

            if (song.getMidiClipById (hit.eventId).isValid())
                showMidiClipMenu (hit.eventId);
            else
                showEventMenu (hit.eventId);
        }
        else if (getLaneArea().contains (e.getPosition()))
        {
            auto index = trackIndexAt (e.position.y);
            showLaneMenu (snapBeat (song, xToBeat (e.position.x), e.mods),
                          index >= 0 ? trackAt (index).getId() : juce::String());
        }
        return;
    }

    if (hit.mode == DragMode::playhead)
    {
        dragMode = DragMode::playhead;
        engine.setPositionInSong (song, xToBeat (e.position.x));
        return;
    }

    if (hit.eventId.isEmpty())
    {
        selectedEventId = {};
        auto index = trackIndexAt (e.position.y);
        selectTrack (index >= 0 ? trackAt (index).getId() : juce::String());
        return;
    }

    selectedEventId = hit.eventId;
    dragMode    = hit.mode;
    dragEventId = hit.eventId;
    downBeat    = xToBeat (e.position.x);
    downY       = e.position.y;

    if (auto clip = song.getMidiClipById (hit.eventId); clip.isValid())
    {
        dragIsMidiClip = true;
        selectedTrackId = clip.getTrackId();
        original = { clip.getStartBeat(), 0.0, clip.getLengthBeats(), 0.0, 0.0, 0.0 };
    }
    else
    {
        auto event = song.getEventById (hit.eventId);
        dragIsMidiClip = false;
        selectedTrackId = event.getTrackId();
        original = { event.getStartBeat(), event.getOffset(), event.getLength(),
                     event.getGainDb(), event.getFadeIn(), event.getFadeOut() };
    }

    beginEdit();   // tout le glisser = une seule étape d'annulation
    layoutHeaders();
    repaint();
}

void TimelineView::mouseDrag (const juce::MouseEvent& e)
{
    auto song = currentSong();
    if (! song.isValid() || dragMode == DragMode::none)
        return;

    auto beat = xToBeat (e.position.x);

    if (dragMode == DragMode::playhead)
    {
        engine.setPositionInSong (song, beat);
        return;
    }

    if (dragMode == DragMode::control)
    {
        auto control = song.getControlById (selectedControlId);
        if (! control.isValid())
            return;

        auto timeline = song.getTimeline();
        auto target = juce::jlimit (0.0, song.getLengthInBeats() - 0.01, beat);

        if (control.getKind() == ControlEvent::Kind::timeSig)
        {
            // Signature : sur le début de mesure le plus proche (jamais la 1re)
            auto bb = timeline.beatToBarBeat (target);
            auto toNext = timeline.barToBeat (bb.bar + 1) - target < target - timeline.barToBeat (bb.bar);
            control.setPosition (juce::jlimit (1, song.getLengthBars() - 1, bb.bar + (toNext ? 1 : 0)), 0.0);
        }
        else
        {
            auto bb = timeline.beatToBarBeat (snapBeat (song, target, e.mods));
            control.setPosition (bb.bar, bb.beat);
        }

        repaint();
        return;
    }

    if (dragMode == DragMode::automationPoint)
    {
        auto lane = song.getAutomationLaneById (dragLaneId);
        auto laneIndex = -1;

        for (int i = 0; i < song.getNumAutomationLanes(); ++i)
            if (song.getAutomationLane (i).getId() == dragLaneId)
                laneIndex = i;

        if (! lane.isValid() || laneIndex < 0 || ! juce::isPositiveAndBelow (dragPoint, (int) dragPoints.size()))
            return;

        // Le point reste entre ses voisins : l'ordre des points ne change pas pendant le glisser.
        auto low  = dragPoint > 0 ? dragPoints[(size_t) dragPoint - 1].beat : 0.0;
        auto high = dragPoint + 1 < (int) dragPoints.size() ? dragPoints[(size_t) dragPoint + 1].beat : song.getLengthInBeats();

        auto& point = dragPoints[(size_t) dragPoint];
        point.beat  = juce::jlimit (low, high, snapBeat (song, beat, e.mods));
        point.value = automationYToValue (laneIndex, e.position.y);
        lane.setPoints (dragPoints);
        repaint();
        return;
    }

    if (dragIsMidiClip)
    {
        auto clip = song.getMidiClipById (dragEventId);
        if (! clip.isValid())
            return;

        if (dragMode == DragMode::move)
        {
            auto start = snapBeat (song, juce::jmax (0.0, original.startBeat + (beat - downBeat)), e.mods);
            clip.setStartBeat (juce::jlimit (0.0, song.getLengthInBeats() - 0.25, start));

            // Vers une autre piste MIDI
            auto index = trackIndexAt (e.position.y);
            if (index >= 0 && trackAt (index).isMidi() && trackAt (index).getId() != clip.getTrackId())
            {
                clip.setTrackId (trackAt (index).getId());
                selectedTrackId = clip.getTrackId();
                layoutHeaders();
            }
        }
        else if (dragMode == DragMode::trimEnd)
        {
            auto end = snapBeat (song, beat, e.mods);
            clip.setLengthBeats (juce::jmax (MidiClip::minLength, end - original.startBeat));
        }

        repaint();
        return;
    }

    auto event = song.getEventById (dragEventId);
    if (! event.isValid())
        return;

    auto originalStartSeconds = song.beatToSeconds (original.startBeat);

    switch (dragMode)
    {
        case DragMode::move:
        {
            auto start = snapBeat (song, juce::jmax (0.0, original.startBeat + (beat - downBeat)), e.mods);
            event.setStartBeat (juce::jlimit (0.0, song.getLengthInBeats() - 0.25, start));

            // Changement de piste en glissant verticalement (pistes audio seulement)
            auto index = trackIndexAt (e.position.y);
            if (index >= 0 && ! trackAt (index).isMidi() && trackAt (index).getId() != event.getTrackId())
            {
                event.setTrackId (trackAt (index).getId());
                selectedTrackId = event.getTrackId();
                layoutHeaders();
            }
            break;
        }

        case DragMode::trimStart:
        {
            // Le début bouge, l'audio reste en place : offset et longueur compensent.
            auto newStartSeconds = song.beatToSeconds (snapBeat (song, juce::jmax (0.0, beat), e.mods));
            auto delta = newStartSeconds - originalStartSeconds;

            delta = juce::jmin (delta, original.length - AudioEvent::minLength * 10.0);  // garde un minimum de longueur
            delta = juce::jmax (delta, -original.offset);                               // pas avant le début du fichier

            event.setStartBeat (song.secondsToBeat (originalStartSeconds + delta));
            event.setOffset (original.offset + delta);
            event.setLength (original.length - delta);
            break;
        }

        case DragMode::trimEnd:
        {
            auto endSeconds = song.beatToSeconds (snapBeat (song, beat, e.mods));
            auto maxLength  = getFileLength (event.getFile()) - original.offset;
            auto length     = endSeconds - originalStartSeconds;

            if (maxLength > 0.0)
                length = juce::jmin (length, maxLength);

            event.setLength (juce::jmax (AudioEvent::minLength * 10.0, length));
            break;
        }

        case DragMode::fadeIn:
            event.setFadeIn (song.beatToSeconds (beat) - originalStartSeconds);
            break;

        case DragMode::fadeOut:
            event.setFadeOut (originalStartSeconds + original.length - song.beatToSeconds (beat));
            break;

        case DragMode::gain:
        {
            auto sensitivity = e.mods.isShiftDown() ? 0.02 : 0.15;   // Maj = réglage fin
            event.setGainDb (original.gainDb - (e.position.y - downY) * sensitivity);
            break;
        }

        case DragMode::playhead:
        case DragMode::none:
        default:
            break;
    }

    repaint();
}

void TimelineView::mouseUp (const juce::MouseEvent&)
{
    if (dragMode == DragMode::automationPoint)
        repaint();

    dragMode = DragMode::none;
}

void TimelineView::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto song = currentSong();
    if (! song.isValid())
        return;

    if (automationDoubleClick (e))
        return;

    // Pistes MIDI : éditer un clip, ou en créer un
    if (getLaneArea().contains (e.getPosition()))
    {
        auto hit = hitTestAt (e.position);

        if (song.getMidiClipById (hit.eventId).isValid())
        {
            openMidiEditor (hit.eventId);
        }
        else if (hit.eventId.isEmpty())
        {
            auto index = trackIndexAt (e.position.y);
            if (index >= 0 && trackAt (index).isMidi())
                addMidiClipAt (xToBeat (e.position.x), trackAt (index).getId());
        }
        return;
    }

    if (! getControlArea().contains (e.getPosition()))
        return;

    auto mouse = e.getScreenPosition();
    juce::Rectangle<int> screenArea (mouse.x - 4, mouse.y - 4, 8, 8);

    if (auto id = controlAt (e.position); id.isNotEmpty())
        openControlEditor (id, screenArea);
    else
        showControlCreateMenu (snapBeat (song, xToBeat (e.position.x), e.mods));
}

void TimelineView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        zoomAround (e.position.x, wheel.deltaY > 0 ? 1.15 : 1.0 / 1.15);
        return;
    }

    auto canScrollVertically = contentHeight() > (float) getLaneArea().getHeight();

    if (e.mods.isShiftDown() || ! canScrollVertically || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        auto delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        scrollBeat -= delta * visibleBeats() * 0.3;
    }
    else
    {
        scrollY -= wheel.deltaY * (float) trackHeight * 2.0f;
    }

    clampScroll();
    updateScrollBar();
    layoutHeaders();
    repaint();
}

bool TimelineView::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (auto song = currentSong(); song.isValid() && song.getControlById (selectedControlId).isValid())
        {
            beginEdit();
            song.removeControl (song.getControlById (selectedControlId));
            selectedControlId = {};
            return true;
        }

        deleteSelectedEvent();
        return true;
    }

    return false;   // les autres touches (Espace…) remontent à la fenêtre
}

//==============================================================================
// Glisser-déposer de fichiers
//==============================================================================
bool TimelineView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& path : files)
        if (engine.canReadAudioFile (juce::File (path)) || midiimport::isMidiFile (juce::File (path)))
            return true;

    return false;
}

void TimelineView::fileDragMove (const juce::StringArray&, int x, int)
{
    auto song = currentSong();
    dropX = song.isValid() ? beatToX (snapBeat (song, juce::jmax (0.0, xToBeat ((float) x)), {})) : -1.0f;
    repaint();
}

void TimelineView::fileDragExit (const juce::StringArray&)
{
    dropX = -1.0f;
    repaint();
}

void TimelineView::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropX = -1.0f;

    auto song = currentSong();
    if (! song.isValid())
        return;

    auto beat  = (float) x >= (float) headerWidth ? snapBeat (song, juce::jmax (0.0, xToBeat ((float) x)), {}) : 0.0;
    auto index = trackIndexAt ((float) y);

    addFiles (files, beat, index >= 0 ? trackAt (index).getId() : juce::String());
}

//==============================================================================
// Actions
//==============================================================================
void TimelineView::addFiles (const juce::StringArray& paths, double startBeat, juce::String targetTrackId)
{
    auto song = currentSong();
    if (! song.isValid())
        return;

    if (startBeat >= song.getLengthInBeats())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, app::name(),
            ui::text ("Cette position est après la fin de la chanson. Allongez la chanson dans l'onglet Show."));
        return;
    }

    beginEdit();   // un import = une seule étape d'annulation

    // Sur une piste existante (du bon type), les fichiers s'enchaînent ; sinon, une piste par fichier.
    auto target = show().getTrackById (targetTrackId);
    auto position = startBeat;
    juce::StringArray rejected;

    // Fichiers MIDI : un clip par fichier
    for (auto& path : paths)
    {
        juce::File file (path);
        if (! midiimport::isMidiFile (file))
            continue;

        auto imported = midiimport::read (file);
        if (! imported.ok)
        {
            rejected.add (file.getFileName());
            continue;
        }

        auto onMidiTrack = target.isValid() && target.isMidi();
        auto trackId = onMidiTrack ? targetTrackId : show().addTrack (currentSong(), file.getFileNameWithoutExtension(), true).getId();
        auto clip = song.addMidiClip (trackId, onMidiTrack ? position : startBeat, imported.lengthBeats,
                                      file.getFileNameWithoutExtension(), imported.content);
        selectedEventId = clip.getId();
        selectedTrackId = trackId;

        if (onMidiTrack)
            position += imported.lengthBeats;
    }

    auto onExistingTrack = target.isValid() && ! target.isMidi();
    position = startBeat;

    for (auto& path : paths)
    {
        juce::File file (path);
        if (midiimport::isMidiFile (file))
            continue;

        auto length = engine.canReadAudioFile (file) ? getFileLength (file) : 0.0;

        if (length <= 0.0)
        {
            rejected.add (file.getFileName());
            continue;
        }

        auto trackId = onExistingTrack ? targetTrackId
                                       : show().addTrack (currentSong(), file.getFileNameWithoutExtension()).getId();

        // Copie dans « <show> - Médias » : le show reste autonome et portable (chemins relatifs)
        auto media = engine.importMedia (file);
        auto event = song.addAudioEvent (trackId, media, onExistingTrack ? position : startBeat, length);
        selectedEventId = event.getId();
        selectedTrackId = trackId;

        if (onExistingTrack)
            position = song.secondsToBeat (song.beatToSeconds (position) + length);
    }

    if (! rejected.isEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
            ui::text ("Fichiers non reconnus (ni audio, ni MIDI) :\n") + rejected.joinIntoString ("\n"));
}

void TimelineView::chooseFilesToImport (double startBeat, juce::String targetTrackId)
{
    chooser = std::make_unique<juce::FileChooser> (ui::text ("Importer des fichiers audio ou MIDI"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   engine.getFormatManager().getWildcardForAllFormats() + ";*.mid;*.midi");

    chooser->launchAsync (juce::FileBrowserComponent::openMode
                            | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, startBeat, targetTrackId] (const juce::FileChooser& fc)
                          {
                              juce::StringArray paths;
                              for (auto& f : fc.getResults())
                                  paths.add (f.getFullPathName());

                              if (paths.isEmpty())
                                  return;

                              // Plusieurs fichiers depuis le bouton : une piste par fichier (stems).
                              addFiles (paths, startBeat, paths.size() == 1 ? targetTrackId : juce::String());
                          });
}

void TimelineView::showEventMenu (const juce::String& eventId)
{
    juce::PopupMenu menu;
    menu.addItem (ui::text ("Normaliser à 0 dB"), [this, eventId] { normalise (eventId); });
    menu.addItem (ui::text ("Gain à 0 dB"), [this, eventId]
    {
        if (auto event = currentSong().getEventById (eventId); event.isValid()) { beginEdit(); event.setGainDb (0.0); }
    });
    menu.addItem (ui::text ("Supprimer les fondus"), [this, eventId]
    {
        if (auto event = currentSong().getEventById (eventId); event.isValid())
        {
            beginEdit();
            event.setFadeIn (0.0);
            event.setFadeOut (0.0);
        }
    });
    menu.addSeparator();
    menu.addItem (ui::text ("Supprimer l'événement"), [this] { deleteSelectedEvent(); });

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::showLaneMenu (double beat, const juce::String& trackId)
{
    juce::PopupMenu menu;

    if (isMidiTrack (trackId))
    {
        menu.addItem (ui::text ("Nouveau clip MIDI ici"), [this, beat, trackId] { addMidiClipAt (beat, trackId); });
        menu.addItem (ui::text ("Importer un fichier MIDI ici…"), [this, beat, trackId] { chooseFilesToImport (beat, trackId); });
    }
    else
    {
        menu.addItem (ui::text ("Importer audio ici…"), [this, beat, trackId] { chooseFilesToImport (beat, trackId); });
    }

    menu.addSeparator();
    menu.addItem (ui::text ("Nouvelle piste audio"), [this]
    {
        beginEdit();
        selectTrack (show().addTrack (currentSong(), "Audio " + juce::String (numTracks() + 1)).getId());
    });
    menu.addItem (ui::text ("Nouvelle piste MIDI"), [this]
    {
        beginEdit();
        selectTrack (show().addTrack (currentSong(), "MIDI " + juce::String (numTracks() + 1), true).getId());
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::showTrackMenu (const juce::String& trackId)
{
    juce::PopupMenu menu;

    auto learn = [this, trackId] (const char* paramId)
    {
        auto mouse = juce::Desktop::getMousePosition();
        MidiLearnView::launch (engine, rack::trackNodeId (trackId), paramId,
                               juce::Rectangle<int> (mouse.x - 4, mouse.y - 4, 8, 8));
    };

    if (! isMidiTrack (trackId))
        menu.addItem (ui::text ("MIDI learn : volume"), [learn] { learn ("volume"); });

    menu.addItem (ui::text ("MIDI learn : mute"),   [learn] { learn ("mute"); });
    menu.addSeparator();
    menu.addItem (ui::text ("Supprimer la piste"), [this, trackId]
    {
        if (auto track = show().getTrackById (trackId); track.isValid())
        {
            beginEdit();   // annulable : la piste et ses événements reviennent
            show().removeTrack (track);
        }
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::deleteSelectedEvent()
{
    auto song = currentSong();

    if (auto clip = song.isValid() ? song.getMidiClipById (selectedEventId) : MidiClip(); clip.isValid())
    {
        beginEdit();
        song.removeMidiClip (clip);
        selectedEventId = {};
        return;
    }

    auto event = song.isValid() ? song.getEventById (selectedEventId) : AudioEvent();

    if (! event.isValid())
        return;

    beginEdit();
    song.removeEvent (event);
    selectedEventId = {};
}

void TimelineView::normalise (const juce::String& eventId)
{
    auto event = currentSong().getEventById (eventId);
    if (! event.isValid())
        return;

    // Gain non destructif : le pic de la portion utilisée est amené à 0 dBFS.
    auto peak = engine.getPeakLevel (event.getFile(), event.getOffset(), event.getLength());

    if (peak <= 0.0f)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, app::name(),
            ui::text ("Impossible de normaliser : l'événement est silencieux ou le fichier est illisible."));
        return;
    }

    beginEdit();
    event.setGainDb (-juce::Decibels::gainToDecibels (peak));
}

void TimelineView::zoomAround (float x, double factor)
{
    auto anchor = xToBeat (x);
    pixelsPerBeat = juce::jlimit (2.0, 400.0, pixelsPerBeat * factor);
    scrollBeat = anchor - (double) (x - (float) headerWidth) / pixelsPerBeat;

    clampScroll();
    updateScrollBar();
    repaint();
}

void TimelineView::selectTrack (const juce::String& trackId)
{
    selectedTrackId = trackId;

    for (auto* h : headers)
        h->repaint();

    repaint();
}

//==============================================================================
// Mise à jour
//==============================================================================
void TimelineView::attachToShow()
{
    listenedState.removeListener (this);
    listenedState = show().getState();
    listenedState.addListener (this);

    selectedEventId = {};
    selectedTrackId = {};
    shownSongId = {};
    midiEditorWindow = nullptr;
    clipContents.clear();
    refreshAll();
}

void TimelineView::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &engine)
    {
        if (listenedState != show().getState())
            attachToShow();
        return;
    }

    repaint();   // une forme d'onde a progressé
}

void TimelineView::refreshAll()
{
    rebuildHeaders();
    updateToolbar();
    clampScroll();
    updateScrollBar();
    repaint();
}

void TimelineView::rebuildHeaders()
{
    juce::StringArray ids;
    for (int i = 0; i < numTracks(); ++i)
        ids.add (trackAt (i).getId());

    juce::StringArray current;
    for (auto* h : headers)
        current.add (h->trackId);

    if (ids != current)
    {
        headers.clear();

        for (auto& id : ids)
            headerContainer.addAndMakeVisible (headers.add (new TrackHeader (*this, id)));
    }

    for (auto* h : headers)
        h->refresh();

    // Lignes d'automation de la chanson affichée
    juce::StringArray laneIds, currentLanes;
    auto song = currentSong();

    for (int i = 0; song.isValid() && i < song.getNumAutomationLanes(); ++i)
        laneIds.add (song.getAutomationLane (i).getId());

    for (auto* h : automationHeaders)
        currentLanes.add (h->laneId);

    if (laneIds != currentLanes)
    {
        automationHeaders.clear();

        for (auto& id : laneIds)
            headerContainer.addAndMakeVisible (automationHeaders.add (new AutomationHeader (*this, id)));
    }

    for (auto* h : automationHeaders)
        h->refresh();

    layoutHeaders();
}

void TimelineView::layoutHeaders()
{
    auto lane = getLaneArea();
    headerContainer.setBounds (0, lane.getY(), headerWidth, lane.getHeight());

    for (int i = 0; i < headers.size(); ++i)
        headers[i]->setBounds (0, (int) ((float) (i * trackHeight) - scrollY), headerWidth, trackHeight);

    for (int i = 0; i < automationHeaders.size(); ++i)
        automationHeaders[i]->setBounds (0, (int) (automationTop (i) - (float) lane.getY()), headerWidth, automationHeight);
}

void TimelineView::clampScroll()
{
    auto song = currentSong();
    auto length = song.isValid() ? song.getLengthInBeats() : 16.0;
    auto maxScroll = juce::jmax (0.0, length + 4.0 - visibleBeats());
    scrollBeat = juce::jlimit (0.0, maxScroll, scrollBeat);

    auto maxY = juce::jmax (0.0f, contentHeight() - (float) getLaneArea().getHeight());
    scrollY = juce::jlimit (0.0f, maxY, scrollY);
}

void TimelineView::updateScrollBar()
{
    auto song = currentSong();
    auto length = song.isValid() ? song.getLengthInBeats() : 16.0;

    hScroll.setRangeLimits (0.0, juce::jmax (length + 4.0, visibleBeats()), juce::dontSendNotification);
    hScroll.setCurrentRange (scrollBeat, visibleBeats(), juce::dontSendNotification);
}

void TimelineView::updateToolbar()
{
    auto song = currentSong();

    if (! song.isValid())
    {
        songLabel.setText ({}, juce::dontSendNotification);
        return;
    }

    auto sig = song.getTimeline().timeSigAtBar (0);
    songLabel.setText (song.getName() + ui::text ("   ·   ")
                         + juce::String (song.getTempoAt (0.0), 1) + " BPM  "
                         + juce::String (sig.numerator) + "/" + juce::String (sig.denominator)
                         + ui::text ("   ·   ") + juce::String (song.getLengthBars()) + ui::text (" mesures"),
                       juce::dontSendNotification);
}

void TimelineView::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    scrollBeat = newRangeStart;
    repaint();
}

void TimelineView::timerCallback()
{
    // La chanson affichée suit la chanson « focus » du moteur.
    auto song = currentSong();
    auto songId = song.isValid() ? song.getId() : juce::String();

    if (songId != shownSongId)
    {
        shownSongId = songId;
        scrollBeat = 0.0;
        selectedEventId = {};
        refreshAll();
    }

    if (! isShowing())   // autre onglet : rien à animer
        return;

    for (auto* h : automationHeaders)
        h->updateValue();

    // Fichiers absents : revérifiés toutes les 2 s (et non à chaque image)
    if (++missingCheckTicks >= 60)
    {
        missingCheckTicks = 0;
        auto changed = false;

        for (auto& [path, missing] : missingFiles)
        {
            auto now = ! juce::File (path).existsAsFile();
            changed = changed || now != missing;
            missing = now;
        }

        if (changed)
            repaint();
    }

    // Tête de lecture
    auto info = engine.getPlayheadInfo();
    float x = -1.0f;

    if (song.isValid() && info.songIndex == show().indexOfSong (song))
    {
        // Suivi automatique pendant la lecture
        if (info.isPlaying && dragMode == DragMode::none)
        {
            auto px = beatToX (info.beatInSong);
            auto lane = getLaneArea();

            if (px > (float) lane.getX() + (float) lane.getWidth() * 0.9f || px < (float) lane.getX())
            {
                scrollBeat = info.beatInSong - visibleBeats() * 0.1;
                clampScroll();
                updateScrollBar();
                repaint();
            }
        }

        x = beatToX (info.beatInSong);
    }

    // Prise en cours : la zone enregistrée grandit
    if (engine.isRecording() && x >= 0.0f)
        repaint (getLaneArea());

    if (x != lastPlayheadX)
    {
        auto top = toolbarHeight, height = getHeight() - toolbarHeight;
        repaint ((int) lastPlayheadX - 2, top, 5, height);
        lastPlayheadX = x;
        repaint ((int) x - 2, top, 5, height);
    }
}

//==============================================================================
void TimelineView::resized()
{
    auto toolbar = getLocalBounds().removeFromTop (toolbarHeight).reduced (8, 6);

    addTrackButton.setBounds (toolbar.removeFromLeft (80));   toolbar.removeFromLeft (6);
    importButton.setBounds (toolbar.removeFromLeft (100));    toolbar.removeFromLeft (6);
    automationButton.setBounds (toolbar.removeFromLeft (120)); toolbar.removeFromLeft (16);
    zoomOutButton.setBounds (toolbar.removeFromLeft (28));    toolbar.removeFromLeft (4);
    zoomInButton.setBounds (toolbar.removeFromLeft (28));     toolbar.removeFromLeft (10);
    snapToggle.setBounds (toolbar.removeFromLeft (120));      toolbar.removeFromLeft (16);

    hintLabel.setBounds (toolbar.removeFromRight (juce::jmin (480, toolbar.getWidth() / 2)));
    songLabel.setBounds (toolbar);

    auto lane = getLaneArea();
    hScroll.setBounds (lane.getX(), lane.getBottom(), lane.getWidth(), scrollBarHeight);

    clampScroll();
    updateScrollBar();
    layoutHeaders();
}
