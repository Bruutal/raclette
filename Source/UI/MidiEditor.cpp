#include "MidiEditor.h"
#include "Strings.h"
#include "Commands.h"

using namespace rc;

namespace
{
    const juce::Colour playheadColour (0xffff5252);
    const juce::Colour lowVelocity    (0xff4fc3f7);
    const juce::Colour highVelocity   (0xffff7043);
    const juce::Colour controlColour  (0xff81c784);

    bool isBlackKey (int pitch)
    {
        switch (pitch % 12) { case 1: case 3: case 6: case 8: case 10: return true; default: return false; }
    }

    juce::Colour velocityColour (int velocity)
    {
        return lowVelocity.interpolatedWith (highVelocity, (float) velocity / 127.0f);
    }

    // Pas de grille, en noires
    struct GridChoice { const char* label; double step; };
    const GridChoice gridChoices[] = {
        { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 },
        { "1/8 triolet", 1.0 / 3.0 }, { "1/16 triolet", 1.0 / 6.0 }, { "Libre", 0.0 }
    };

    // Identifiant de ComboBox d'un contrôleur (-1 = Program Change)
    int controllerToId (int controller)   { return controller + 2; }
    int idToController (int id)           { return id - 2; }

    const int commonControllers[] = { midi::sustain, midi::programChange, 1, 7, 10, 11, 2, 4, 66, 67 };

    constexpr double minNoteLength = 1.0 / 64.0;
}

//==============================================================================
MidiEditor::MidiEditor (ShowEngine& e, juce::String songToEdit, juce::String clipToEdit)
    : engine (e), songId (std::move (songToEdit)), clipId (std::move (clipToEdit))
{
    titleLabel.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));

    gridLabel.setText (ui::text ("Grille"), juce::dontSendNotification);
    for (int i = 0; i < juce::numElementsInArray (gridChoices); ++i)
        gridBox.addItem (ui::text (gridChoices[i].label), i + 1);
    gridBox.setSelectedId (3, juce::dontSendNotification);   // 1/16
    gridBox.onChange = [this] { repaint(); };

    velocityLabel.setText (ui::text ("Vélocité"), juce::dontSendNotification);
    velocitySlider.setSliderStyle (juce::Slider::LinearBar);
    velocitySlider.setRange (1.0, 127.0, 1.0);
    velocitySlider.setValue (100.0, juce::dontSendNotification);
    velocitySlider.setTooltip (ui::text ("Vélocité des nouvelles notes"));

    laneLabel.setText (ui::text ("Contrôleur"), juce::dontSendNotification);
    controllerBox.onChange = [this]
    {
        if (controllerBox.getSelectedId() > 0)
        {
            laneController = idToController (controllerBox.getSelectedId());
            selectedControl = -1;
            repaint();
        }
    };

    quantizeButton.setButtonText (ui::text ("Quantifier"));
    quantizeButton.setTooltip (ui::text ("Aligne le début des notes sélectionnées (ou de toutes) sur la grille  (Q)"));
    quantizeButton.onClick = [this] { quantizeSelection(); };

    zoomOutButton.setButtonText (ui::text ("−"));
    zoomInButton.setButtonText ("+");
    zoomOutButton.onClick = [this] { zoomAround ((float) noteArea().getCentreX(), 1.0 / 1.5); };
    zoomInButton.onClick  = [this] { zoomAround ((float) noteArea().getCentreX(), 1.5); };

    for (auto* c : std::initializer_list<juce::Component*> {
             &titleLabel, &gridLabel, &gridBox, &velocityLabel, &velocitySlider, &laneLabel, &controllerBox,
             &quantizeButton, &zoomOutButton, &zoomInButton, &hScroll, &vScroll })
    {
        addAndMakeVisible (c);
        c->setWantsKeyboardFocus (false);
    }

    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    listenedState = engine.getShow().getState();
    listenedState.addListener (this);

    reloadFromModel();

    // Hauteur affichée : centrée sur les notes du clip (sinon sur le do central).
    if (! content.notes.empty())
    {
        int sum = 0;
        for (auto& n : content.notes)
            sum += n.pitch;
        downPitch = sum / (int) content.notes.size();
    }

    setWantsKeyboardFocus (true);
    setSize (1000, 640);
    startTimerHz (30);
}

MidiEditor::~MidiEditor()
{
    stopPreview();
    listenedState.removeListener (this);
}

//==============================================================================
// Modèle
//==============================================================================
Song MidiEditor::song() const
{
    return engine.getShow().getSongById (songId);
}

MidiClip MidiEditor::clip() const
{
    auto s = song();
    return s.isValid() ? s.getMidiClipById (clipId) : MidiClip();
}

void MidiEditor::reloadFromModel()
{
    auto c = clip();
    if (! c.isValid())
        return;

    content = c.getContent();
    lastWritten = c.getData();
    selection.assign (content.notes.size(), 0);
    selectedControl = -1;

    updateTitle();
    rebuildControllerBox();
    updateScrollBars();
    repaint();
}

void MidiEditor::updateTitle()
{
    auto c = clip();
    auto track = engine.getShow().getTrackById (c.getTrackId());

    titleLabel.setText (c.getName() + ui::text ("   ·   ") + (track.isValid() ? track.getName() : juce::String())
                          + ui::text ("   ·   canal ") + juce::String (track.isValid() ? track.getMidiChannel() : 1),
                        juce::dontSendNotification);
}

void MidiEditor::commit()
{
    auto c = clip();
    if (! c.isValid())
        return;

    c.setContent (content);
    lastWritten = c.getData();
    rebuildControllerBox();
    repaint();
}

void MidiEditor::beginGesture()
{
    engine.getShow().getUndoManager().beginNewTransaction();
}

void MidiEditor::handleAsyncUpdate()
{
    auto c = clip();

    if (! c.isValid() || listenedState != engine.getShow().getState())
    {
        if (onClipGone != nullptr)
            onClipGone();
        return;
    }

    // Modification extérieure (annuler, rétablir…) : on relit le clip.
    if (c.getData() != lastWritten && drag == Drag::none)
        reloadFromModel();
    else
    {
        updateTitle();
        repaint();
    }
}

//==============================================================================
// Géométrie
//==============================================================================
juce::Rectangle<int> MidiEditor::rulerArea() const
{
    return { keyboardWidth, toolbarHeight, juce::jmax (0, getWidth() - keyboardWidth - scrollBarSize), rulerHeight };
}

juce::Rectangle<int> MidiEditor::noteArea() const
{
    auto top = toolbarHeight + rulerHeight;
    auto bottom = getHeight() - scrollBarSize - controllerHeight - velocityHeight - 2 * laneGap;
    return { keyboardWidth, top, juce::jmax (0, getWidth() - keyboardWidth - scrollBarSize), juce::jmax (0, bottom - top) };
}

juce::Rectangle<int> MidiEditor::keyboardArea() const
{
    auto n = noteArea();
    return { 0, n.getY(), keyboardWidth, n.getHeight() };
}

juce::Rectangle<int> MidiEditor::velocityArea() const
{
    auto n = noteArea();
    return { n.getX(), n.getBottom() + laneGap, n.getWidth(), velocityHeight };
}

juce::Rectangle<int> MidiEditor::controllerArea() const
{
    auto v = velocityArea();
    return { v.getX(), v.getBottom() + laneGap, v.getWidth(), controllerHeight };
}

float MidiEditor::beatToX (double clipBeat) const
{
    return (float) keyboardWidth + (float) ((clipBeat - scrollBeat) * pixelsPerBeat);
}

double MidiEditor::xToBeat (float x) const
{
    return scrollBeat + (double) (x - (float) keyboardWidth) / pixelsPerBeat;
}

float MidiEditor::pitchToY (int pitch) const
{
    return (float) noteArea().getY() + (float) (127 - pitch) * noteHeight - scrollY;
}

int MidiEditor::yToPitch (float y) const
{
    auto row = (int) std::floor ((y - (float) noteArea().getY() + scrollY) / noteHeight);
    return juce::jlimit (0, 127, 127 - row);
}

juce::Rectangle<float> MidiEditor::noteBounds (const midi::Note& n) const
{
    auto x1 = beatToX (n.beat), x2 = beatToX (n.beat + n.length);
    return { x1, pitchToY (n.pitch) + 1.0f, juce::jmax (3.0f, x2 - x1), noteHeight - 1.0f };
}

double MidiEditor::gridStep() const
{
    auto index = gridBox.getSelectedId() - 1;
    return juce::isPositiveAndBelow (index, juce::numElementsInArray (gridChoices)) ? gridChoices[index].step : 0.25;
}

double MidiEditor::snap (double clipBeat, const juce::ModifierKeys& mods, bool floorToCell) const
{
    auto step = gridStep();
    auto c = clip();

    if (step <= 0.0 || mods.isAltDown() || ! c.isValid())
        return clipBeat;

    // La grille part du début de chaque mesure de la chanson (le clip peut ne pas
    // commencer sur une mesure, et les signatures peuvent changer).
    auto timeline = song().getTimeline();
    auto absolute = juce::jmax (0.0, c.getStartBeat() + clipBeat);
    auto bb = timeline.beatToBarBeat (absolute);
    auto barStart = timeline.barToBeat (bb.bar);
    auto barLength = timeline.beatsPerBarAt (bb.bar);

    auto cells = bb.beat / step;
    auto snapped = (floorToCell ? std::floor (cells + 1.0e-9) : std::round (cells)) * step;
    snapped = juce::jmin (snapped, barLength);

    return barStart + snapped - c.getStartBeat();
}

int MidiEditor::noteAt (juce::Point<float> p, bool& onRightEdge) const
{
    onRightEdge = false;

    for (int i = (int) content.notes.size(); --i >= 0;)
    {
        auto r = noteBounds (content.notes[(size_t) i]);

        if (r.contains (p))
        {
            onRightEdge = r.getWidth() > 10.0f && p.x > r.getRight() - 5.0f;
            return i;
        }
    }

    return -1;
}

int MidiEditor::controlPointAt (juce::Point<float> p) const
{
    int best = -1;
    float bestDistance = 6.0f;

    for (int i = 0; i < (int) content.controls.size(); ++i)
    {
        auto& c = content.controls[(size_t) i];
        if (c.controller != laneController)
            continue;

        auto distance = std::abs (beatToX (c.beat) - p.x);
        if (distance <= bestDistance)
        {
            best = i;
            bestDistance = distance;
        }
    }

    return best;
}

int MidiEditor::valueAtY (float y) const
{
    auto area = controllerArea().toFloat().reduced (0.0f, 4.0f);
    auto value = juce::roundToInt (127.0f * (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()));

    if (laneController == midi::sustain)
        return value >= 64 ? 127 : 0;

    return juce::jlimit (0, 127, value);
}

//==============================================================================
// Dessin
//==============================================================================
void MidiEditor::paint (juce::Graphics& g)
{
    auto bg = findColour (juce::ResizableWindow::backgroundColourId);
    g.fillAll (bg.darker (0.1f));

    g.setColour (bg.darker (0.3f));
    g.fillRect (0, 0, getWidth(), toolbarHeight);

    auto s = song();
    auto c = clip();

    if (! s.isValid() || ! c.isValid())
        return;

    paintRuler (g, s);

    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (noteArea());
        paintGrid (g, s, noteArea(), true);
        paintNotes (g);
    }

    paintKeyboard (g);

    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (velocityArea());
        g.setColour (bg.darker (0.25f));
        g.fillRect (velocityArea());
        paintGrid (g, s, velocityArea(), false);
        paintVelocities (g);
    }

    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (controllerArea());
        g.setColour (bg.darker (0.25f));
        g.fillRect (controllerArea());
        paintGrid (g, s, controllerArea(), false);
        paintControllers (g);
    }

    // Étiquettes des lignes du bas, dans la colonne du clavier
    auto text = findColour (juce::Label::textColourId);
    g.setColour (text.withAlpha (0.65f));
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawFittedText (ui::text ("Vélocité"), juce::Rectangle<int> (4, velocityArea().getY(), keyboardWidth - 8, velocityHeight),
                      juce::Justification::centred, 2);
    g.drawFittedText (midi::controllerName (laneController),
                      juce::Rectangle<int> (4, controllerArea().getY(), keyboardWidth - 8, controllerHeight),
                      juce::Justification::centred, 4);

    paintPlayhead (g);
}

void MidiEditor::paintRuler (juce::Graphics& g, const Song& s)
{
    auto ruler = rulerArea();
    auto text = findColour (juce::Label::textColourId);
    auto c = clip();

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (ruler);
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).darker (0.2f));
    g.fillRect (ruler);

    auto timeline = s.getTimeline();
    auto clipStart = c.getStartBeat();
    auto firstBar = timeline.beatToBarBeat (juce::jmax (0.0, clipStart + scrollBeat)).bar;

    g.setFont (juce::Font (juce::FontOptions (12.0f)));

    for (int bar = firstBar; bar <= s.getLengthBars() + 64; ++bar)
    {
        auto x = beatToX (timeline.barToBeat (bar) - clipStart);
        if (x > (float) ruler.getRight())
            break;

        g.setColour (text.withAlpha (0.5f));
        g.fillRect (x, (float) ruler.getY(), 1.0f, (float) ruler.getHeight());
        g.setColour (text.withAlpha (0.85f));
        g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, (float) ruler.getY(), 40.0f, (float) ruler.getHeight()),
                    juce::Justification::centredLeft);
    }

    // Fin du clip
    auto endX = beatToX (c.getLengthBeats());
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float> (endX, (float) ruler.getY(), juce::jmax (0.0f, (float) ruler.getRight() - endX), (float) ruler.getHeight()));
}

void MidiEditor::paintGrid (juce::Graphics& g, const Song& s, juce::Rectangle<int> area, bool rows)
{
    auto text = findColour (juce::Label::textColourId);
    auto bg = findColour (juce::ResizableWindow::backgroundColourId);
    auto c = clip();

    // Lignes des notes : touches noires plus sombres, do plus marqués
    if (rows)
    {
        for (int pitch = 0; pitch < 128; ++pitch)
        {
            auto y = pitchToY (pitch);
            if (y > (float) area.getBottom() || y + noteHeight < (float) area.getY())
                continue;

            g.setColour (isBlackKey (pitch) ? bg.darker (0.28f) : bg.darker (0.12f));
            g.fillRect ((float) area.getX(), y, (float) area.getWidth(), noteHeight);

            g.setColour (text.withAlpha (pitch % 12 == 0 ? 0.16f : 0.05f));
            g.fillRect ((float) area.getX(), y + noteHeight - 1.0f, (float) area.getWidth(), 1.0f);
        }
    }

    // Colonnes : mesures, temps, pas de grille
    auto timeline = s.getTimeline();
    auto clipStart = c.getStartBeat();
    auto step = gridStep();
    auto firstBar = timeline.beatToBarBeat (juce::jmax (0.0, clipStart + scrollBeat)).bar;

    for (int bar = firstBar; bar <= s.getLengthBars() + 64; ++bar)
    {
        auto barBeat = timeline.barToBeat (bar) - clipStart;
        auto x = beatToX (barBeat);
        if (x > (float) area.getRight())
            break;

        g.setColour (text.withAlpha (0.22f));
        g.fillRect (x, (float) area.getY(), 1.0f, (float) area.getHeight());

        auto barLength = timeline.beatsPerBarAt (bar);

        if (step > 0.0 && step * pixelsPerBeat >= 6.0)
        {
            for (auto b = step; b < barLength - 1.0e-6; b += step)
            {
                auto onBeat = std::abs (b - std::round (b)) < 1.0e-6;
                g.setColour (text.withAlpha (onBeat ? 0.1f : 0.045f));
                g.fillRect (beatToX (barBeat + b), (float) area.getY(), 1.0f, (float) area.getHeight());
            }
        }
    }

    // Avant le début et après la fin du clip : rien n'y est joué
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    auto startX = beatToX (0.0), endX = beatToX (c.getLengthBeats());
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom ((float) area.getX(), (float) area.getY(),
                                                            juce::jlimit ((float) area.getX(), (float) area.getRight(), startX), (float) area.getBottom()));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jlimit ((float) area.getX(), (float) area.getRight(), endX), (float) area.getY(),
                                                            (float) area.getRight(), (float) area.getBottom()));
}

void MidiEditor::paintNotes (juce::Graphics& g)
{
    auto length = clip().getLengthBeats();
    auto visible = noteArea().toFloat();

    for (size_t i = 0; i < content.notes.size(); ++i)
    {
        auto& n = content.notes[i];
        auto r = noteBounds (n);

        if (! r.intersects (visible))
            continue;

        auto outside = n.beat >= length;
        auto colour = velocityColour (n.velocity).withAlpha (outside ? 0.35f : 1.0f);

        g.setColour (colour);
        g.fillRoundedRectangle (r, 2.0f);

        if (selection[i])
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r.reduced (0.5f), 2.0f, 1.8f);
        }
        else
        {
            g.setColour (colour.darker (0.5f));
            g.drawRoundedRectangle (r.reduced (0.5f), 2.0f, 1.0f);
        }

        if (r.getWidth() > 34.0f && noteHeight >= 11.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.75f));
            g.setFont (juce::Font (juce::FontOptions (juce::jmin (11.0f, noteHeight - 1.0f))));
            g.drawText (midi::noteName (n.pitch), r.reduced (3.0f, 0.0f), juce::Justification::centredLeft, false);
        }
    }

    if (drag == Drag::lasso)
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (lasso);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.drawRect (lasso, 1.0f);
    }
}

void MidiEditor::paintKeyboard (juce::Graphics& g)
{
    auto area = keyboardArea();

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);
    g.setColour (juce::Colour (0xffeeeeee));
    g.fillRect (area);

    for (int pitch = 0; pitch < 128; ++pitch)
    {
        auto y = pitchToY (pitch);
        if (y > (float) area.getBottom() || y + noteHeight < (float) area.getY())
            continue;

        auto row = juce::Rectangle<float> ((float) area.getX(), y, (float) area.getWidth(), noteHeight);

        if (pitch == previewPitch)
        {
            g.setColour (lowVelocity);
            g.fillRect (row);
        }
        else if (isBlackKey (pitch))
        {
            g.setColour (juce::Colour (0xff222222));
            g.fillRect (row.withWidth ((float) area.getWidth() * 0.62f));
        }

        g.setColour (juce::Colours::black.withAlpha (0.18f));
        g.fillRect (row.getX(), row.getBottom() - 1.0f, row.getWidth(), 1.0f);

        if (pitch % 12 == 0 && noteHeight >= 8.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.8f));
            g.setFont (juce::Font (juce::FontOptions (juce::jmin (11.0f, noteHeight))));
            g.drawText (midi::noteName (pitch), row.reduced (4.0f, 0.0f), juce::Justification::centredRight, false);
        }
    }

    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRect (area.getRight() - 1, area.getY(), 1, area.getHeight());
}

void MidiEditor::paintVelocities (juce::Graphics& g)
{
    auto area = velocityArea().toFloat().reduced (0.0f, 4.0f);

    for (size_t i = 0; i < content.notes.size(); ++i)
    {
        auto& n = content.notes[i];
        auto x = beatToX (n.beat);

        if (x < area.getX() - 4.0f || x > area.getRight() + 4.0f)
            continue;

        auto height = area.getHeight() * (float) n.velocity / 127.0f;
        auto colour = velocityColour (n.velocity);

        g.setColour (selection[i] ? juce::Colours::white : colour);
        g.fillRect (x, area.getBottom() - height, 2.0f, height);
        g.fillEllipse (x - 3.0f, area.getBottom() - height - 3.0f, 7.0f, 7.0f);
    }
}

void MidiEditor::paintControllers (juce::Graphics& g)
{
    auto area = controllerArea().toFloat().reduced (0.0f, 4.0f);
    auto text = findColour (juce::Label::textColourId);

    auto valueToY = [&area] (int value) { return area.getBottom() - area.getHeight() * (float) value / 127.0f; };

    // Points du contrôleur affiché, dans l'ordre du temps
    std::vector<int> points;
    for (int i = 0; i < (int) content.controls.size(); ++i)
        if (content.controls[(size_t) i].controller == laneController)
            points.push_back (i);

    std::stable_sort (points.begin(), points.end(), [this] (int a, int b)
                      { return content.controls[(size_t) a].beat < content.controls[(size_t) b].beat; });

    g.setFont (juce::Font (juce::FontOptions (11.0f)));

    if (laneController == midi::programChange)
    {
        for (auto i : points)
        {
            auto& c = content.controls[(size_t) i];
            auto x = beatToX (c.beat);
            auto y = valueToY (c.value);

            g.setColour (i == selectedControl ? juce::Colours::white : controlColour);
            g.fillRect (x, area.getY(), 2.0f, area.getHeight());
            g.fillEllipse (x - 4.0f, y - 4.0f, 9.0f, 9.0f);
            g.drawText ("PC " + juce::String (c.value), juce::Rectangle<float> (x + 6.0f, area.getY(), 70.0f, 14.0f),
                        juce::Justification::centredLeft);
        }
        return;
    }

    // CC : valeur tenue jusqu'au point suivant (escalier)
    juce::Path path;
    auto right = area.getRight() + 10.0f;

    for (size_t k = 0; k < points.size(); ++k)
    {
        auto& c = content.controls[(size_t) points[k]];
        auto x = beatToX (c.beat);
        auto y = valueToY (c.value);
        auto nextX = k + 1 < points.size() ? beatToX (content.controls[(size_t) points[k + 1]].beat) : right;

        if (laneController == midi::sustain)
        {
            if (c.value >= 64)
            {
                g.setColour (controlColour.withAlpha (0.35f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x, area.getY() + area.getHeight() * 0.25f,
                                                                        nextX, area.getBottom()));
            }
        }
        else
        {
            if (k == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);

            path.lineTo (nextX, y);
        }
    }

    if (! path.isEmpty())
    {
        g.setColour (controlColour);
        g.strokePath (path, juce::PathStrokeType (1.6f));
    }

    for (auto i : points)
    {
        auto& c = content.controls[(size_t) i];
        auto x = beatToX (c.beat);
        auto y = valueToY (c.value);

        g.setColour (i == selectedControl ? juce::Colours::white : controlColour.brighter (0.3f));
        g.fillEllipse (x - 4.0f, y - 4.0f, 9.0f, 9.0f);

        if (i == selectedControl)
        {
            auto label = laneController == midi::sustain ? juce::String (c.value >= 64 ? ui::text ("enfoncé") : ui::text ("relâché"))
                                                          : juce::String (c.value);
            g.setColour (text);
            g.drawText (label, juce::Rectangle<float> (x + 7.0f, juce::jlimit (area.getY(), area.getBottom() - 14.0f, y - 16.0f), 70.0f, 14.0f),
                        juce::Justification::centredLeft);
        }
    }

    if (points.empty())
    {
        g.setColour (text.withAlpha (0.4f));
        g.drawText (ui::text ("Double-clic pour ajouter un point"), area, juce::Justification::centred);
    }
}

void MidiEditor::paintPlayhead (juce::Graphics& g)
{
    if (lastPlayheadX < (float) keyboardWidth || lastPlayheadX > (float) noteArea().getRight())
        return;

    g.setColour (playheadColour);
    g.fillRect (lastPlayheadX - 0.5f, (float) toolbarHeight, 2.0f, (float) (controllerArea().getBottom() - toolbarHeight));
}

//==============================================================================
// Souris
//==============================================================================
void MidiEditor::mouseMove (const juce::MouseEvent& e)
{
    if (noteArea().contains (e.getPosition()))
    {
        bool edge = false;
        auto index = noteAt (e.position, edge);
        setMouseCursor (index < 0 ? juce::MouseCursor::NormalCursor
                                  : edge ? juce::MouseCursor::LeftRightResizeCursor
                                         : juce::MouseCursor::DraggingHandCursor);
    }
    else if (controllerArea().contains (e.getPosition()))
    {
        setMouseCursor (controlPointAt (e.position) >= 0 ? juce::MouseCursor::DraggingHandCursor
                                                          : juce::MouseCursor::CrosshairCursor);
    }
    else if (velocityArea().contains (e.getPosition()))
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    else
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }
}

void MidiEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    drag = Drag::none;

    auto pos = e.getPosition();

    // --- Clavier : écouter une note ---------------------------------------------
    if (keyboardArea().contains (pos))
    {
        drag = Drag::keyboard;
        startPreview (yToPitch (e.position.y), (int) velocitySlider.getValue());
        return;
    }

    // --- Notes --------------------------------------------------------------------
    if (noteArea().contains (pos))
    {
        bool edge = false;
        auto index = noteAt (e.position, edge);
        selectedControl = -1;

        if (index < 0)
        {
            if (e.mods.isPopupMenu())
                return;

            // Lasso
            if (! e.mods.isShiftDown())
                std::fill (selection.begin(), selection.end(), 0);

            selectionBeforeLasso = selection;
            drag = Drag::lasso;
            lasso = { e.position, e.position };
            repaint();
            return;
        }

        if (e.mods.isShiftDown() || e.mods.isCommandDown())
        {
            selection[(size_t) index] = isSelected (index) ? 0 : 1;
            repaint();

            if (! isSelected (index))
                return;
        }
        else if (! isSelected (index))
        {
            selectOnly (index);
        }

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem (ui::text ("Supprimer"), [this] { deleteSelection(); });
            menu.addItem (ui::text ("Quantifier"), [this] { quantizeSelection(); });
            menu.addItem (ui::text ("Dupliquer"), [this] { duplicateSelection(); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }

        drag = edge ? Drag::resizeNotes : Drag::moveNotes;
        anchorNote = index;
        downBeat = xToBeat (e.position.x);
        downPitch = yToPitch (e.position.y);
        originalNotes = content.notes;
        beginGesture();

        auto& n = content.notes[(size_t) index];
        startPreview (n.pitch, n.velocity);
        repaint();
        return;
    }

    // --- Vélocités --------------------------------------------------------------------
    if (velocityArea().contains (pos))
    {
        drag = Drag::velocity;
        beginGesture();
        lastVelocityX = e.position.x;

        auto area = velocityArea().toFloat().reduced (0.0f, 4.0f);
        auto value = juce::jlimit (1, 127, juce::roundToInt (127.0f * (area.getBottom() - e.position.y) / area.getHeight()));

        if (setVelocityAt (e.position.x, value, true))
            commit();
        return;
    }

    // --- Contrôleurs ----------------------------------------------------------------
    if (controllerArea().contains (pos))
    {
        auto index = controlPointAt (e.position);
        selectedControl = index;
        repaint();

        if (index < 0)
            return;

        if (e.mods.isPopupMenu())
        {
            beginGesture();
            content.controls.erase (content.controls.begin() + index);
            selectedControl = -1;
            commit();
            return;
        }

        drag = Drag::controlPoint;
        beginGesture();
    }
}

void MidiEditor::mouseDrag (const juce::MouseEvent& e)
{
    switch (drag)
    {
        case Drag::keyboard:
        {
            auto pitch = yToPitch (e.position.y);
            if (pitch != previewPitch)
                startPreview (pitch, (int) velocitySlider.getValue());
            break;
        }

        case Drag::lasso:
        {
            lasso = juce::Rectangle<float> (e.mouseDownPosition, e.position);
            selection = selectionBeforeLasso;

            for (size_t i = 0; i < content.notes.size(); ++i)
                if (noteBounds (content.notes[i]).intersects (lasso))
                    selection[i] = 1;

            repaint();
            break;
        }

        case Drag::moveNotes:
        {
            if (! juce::isPositiveAndBelow (anchorNote, (int) originalNotes.size()))
                break;

            auto& anchor = originalNotes[(size_t) anchorNote];
            auto deltaBeat = snap (anchor.beat + (xToBeat (e.position.x) - downBeat), e.mods) - anchor.beat;
            auto deltaPitch = yToPitch (e.position.y) - downPitch;

            // Toute la sélection garde sa forme : on borne le déplacement
            for (auto i : selectedIndices())
            {
                auto& o = originalNotes[(size_t) i];
                deltaBeat = juce::jmax (deltaBeat, -o.beat);
                deltaPitch = juce::jlimit (-o.pitch, 127 - o.pitch, deltaPitch);
            }

            for (auto i : selectedIndices())
            {
                auto& o = originalNotes[(size_t) i];
                content.notes[(size_t) i].beat  = o.beat + deltaBeat;
                content.notes[(size_t) i].pitch = o.pitch + deltaPitch;
            }

            auto newPitch = anchor.pitch + deltaPitch;
            if (newPitch != previewPitch)
                startPreview (newPitch, anchor.velocity);

            commit();
            break;
        }

        case Drag::resizeNotes:
        {
            if (! juce::isPositiveAndBelow (anchorNote, (int) originalNotes.size()))
                break;

            auto& anchor = originalNotes[(size_t) anchorNote];
            auto anchorEnd = anchor.beat + anchor.length;
            auto newEnd = snap (anchorEnd + (xToBeat (e.position.x) - downBeat), e.mods);
            auto delta = newEnd - anchorEnd;
            auto minimum = gridStep() > 0.0 && ! e.mods.isAltDown() ? gridStep() : minNoteLength;

            for (auto i : selectedIndices())
                content.notes[(size_t) i].length = juce::jmax (minimum, originalNotes[(size_t) i].length + delta);

            lastNoteLength = content.notes[(size_t) anchorNote].length;
            commit();
            break;
        }

        case Drag::velocity:
        {
            auto area = velocityArea().toFloat().reduced (0.0f, 4.0f);
            auto value = juce::jlimit (1, 127, juce::roundToInt (127.0f * (area.getBottom() - e.position.y) / area.getHeight()));

            // Peinture : toutes les notes entre la position précédente et la nouvelle
            auto x1 = juce::jmin (lastVelocityX, e.position.x), x2 = juce::jmax (lastVelocityX, e.position.x);
            bool changed = false;

            for (auto x = x1; x <= x2; x += 2.0f)
                changed = setVelocityAt (x, value, false) || changed;

            changed = setVelocityAt (e.position.x, value, true) || changed;
            lastVelocityX = e.position.x;

            if (changed)
                commit();
            break;
        }

        case Drag::controlPoint:
        {
            if (! juce::isPositiveAndBelow (selectedControl, (int) content.controls.size()))
                break;

            auto& c = content.controls[(size_t) selectedControl];
            c.beat = juce::jmax (0.0, snap (xToBeat (e.position.x), e.mods));
            c.value = valueAtY (e.position.y);
            commit();
            break;
        }

        case Drag::none:
        default:
            break;
    }
}

void MidiEditor::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::lasso)
        repaint();

    drag = Drag::none;
    stopPreview();
}

void MidiEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto pos = e.getPosition();

    if (noteArea().contains (pos))
    {
        bool edge = false;
        auto index = noteAt (e.position, edge);
        beginGesture();

        if (index >= 0)
        {
            content.notes.erase (content.notes.begin() + index);
            selection.erase (selection.begin() + index);
        }
        else
        {
            midi::Note n;
            n.beat = juce::jmax (0.0, snap (xToBeat (e.position.x), e.mods, true));
            n.pitch = yToPitch (e.position.y);
            n.velocity = (int) velocitySlider.getValue();
            n.length = lastNoteLength;

            content.notes.push_back (n);
            selection.assign (content.notes.size(), 0);
            selection.back() = 1;
            previewBriefly (n.pitch, n.velocity);
        }

        drag = Drag::none;
        commit();
        return;
    }

    if (controllerArea().contains (pos))
    {
        beginGesture();

        if (auto index = controlPointAt (e.position); index >= 0)
        {
            content.controls.erase (content.controls.begin() + index);
            selectedControl = -1;
        }
        else
        {
            midi::Control c;
            c.beat = juce::jmax (0.0, snap (xToBeat (e.position.x), e.mods));
            c.controller = laneController;
            c.value = valueAtY (e.position.y);
            content.controls.push_back (c);
            selectedControl = (int) content.controls.size() - 1;
        }

        drag = Drag::none;
        commit();
    }
}

void MidiEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown())
    {
        zoomAround (e.position.x, wheel.deltaY > 0 ? 1.15 : 1.0 / 1.15);
        return;
    }

    if (e.mods.isAltDown())   // zoom vertical
    {
        noteHeight = juce::jlimit (6.0f, 28.0f, noteHeight + (wheel.deltaY > 0 ? 1.0f : -1.0f));
        clampScroll();
        updateScrollBars();
        repaint();
        return;
    }

    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        auto delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        scrollBeat -= delta * (noteArea().getWidth() / pixelsPerBeat) * 0.3;
    }
    else
    {
        scrollY -= wheel.deltaY * noteHeight * 12.0f;
    }

    clampScroll();
    updateScrollBars();
    repaint();
}

bool MidiEditor::keyPressed (const juce::KeyPress& key)
{
    auto cmd = juce::ModifierKeys::commandModifier;
    auto shift = juce::ModifierKeys::shiftModifier;
    auto& undo = engine.getShow().getUndoManager();

    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (juce::isPositiveAndBelow (selectedControl, (int) content.controls.size()))
        {
            beginGesture();
            content.controls.erase (content.controls.begin() + selectedControl);
            selectedControl = -1;
            commit();
        }
        else
        {
            deleteSelection();
        }
        return true;
    }

    if (key == juce::KeyPress ('a', cmd, 0))
    {
        std::fill (selection.begin(), selection.end(), 1);
        repaint();
        return true;
    }

    // Les combinaisons avec Ctrl / Cmd restent aux raccourcis de jeu (parties…).
    auto plainOrShift = ! key.getModifiers().isCommandDown() && ! key.getModifiers().isAltDown();

    if (plainOrShift && key.getKeyCode() == juce::KeyPress::upKey)     { transposeSelection (key.getModifiers().isShiftDown() ? 12 : 1); return true; }
    if (plainOrShift && key.getKeyCode() == juce::KeyPress::downKey)   { transposeSelection (key.getModifiers().isShiftDown() ? -12 : -1); return true; }

    if (plainOrShift && (key.getKeyCode() == juce::KeyPress::leftKey || key.getKeyCode() == juce::KeyPress::rightKey))
    {
        auto step = gridStep() > 0.0 ? gridStep() : 0.25;
        moveSelection (key.getKeyCode() == juce::KeyPress::leftKey ? -step : step);
        return true;
    }

    if (key == juce::KeyPress ('q'))                    { quantizeSelection(); return true; }
    if (key == juce::KeyPress ('d', cmd, 0))            { duplicateSelection(); return true; }
    if (key == juce::KeyPress ('z', cmd, 0))            { undo.undo(); return true; }
    if (key == juce::KeyPress ('z', cmd | shift, 0) || key == juce::KeyPress ('y', cmd, 0))  { undo.redo(); return true; }

    return false;
}

//==============================================================================
// Édition
//==============================================================================
bool MidiEditor::isSelected (int index) const
{
    return juce::isPositiveAndBelow (index, (int) selection.size()) && selection[(size_t) index] != 0;
}

void MidiEditor::selectOnly (int index)
{
    std::fill (selection.begin(), selection.end(), 0);
    if (juce::isPositiveAndBelow (index, (int) selection.size()))
        selection[(size_t) index] = 1;
    repaint();
}

std::vector<int> MidiEditor::selectedIndices() const
{
    std::vector<int> result;
    for (size_t i = 0; i < selection.size(); ++i)
        if (selection[i])
            result.push_back ((int) i);
    return result;
}

void MidiEditor::deleteSelection()
{
    auto indices = selectedIndices();
    if (indices.empty())
        return;

    beginGesture();

    for (auto it = indices.rbegin(); it != indices.rend(); ++it)
        content.notes.erase (content.notes.begin() + *it);

    selection.assign (content.notes.size(), 0);
    commit();
}

void MidiEditor::transposeSelection (int semitones)
{
    auto indices = selectedIndices();
    if (indices.empty())
        return;

    for (auto i : indices)
        semitones = juce::jlimit (-content.notes[(size_t) i].pitch, 127 - content.notes[(size_t) i].pitch, semitones);

    if (semitones == 0)
        return;

    beginGesture();
    for (auto i : indices)
        content.notes[(size_t) i].pitch += semitones;

    commit();
    previewBriefly (content.notes[(size_t) indices.front()].pitch, content.notes[(size_t) indices.front()].velocity);
}

void MidiEditor::previewBriefly (int pitch, int velocity)
{
    startPreview (pitch, velocity);

    juce::Timer::callAfterDelay (250, [safe = juce::Component::SafePointer<MidiEditor> (this), pitch]
    {
        if (safe != nullptr && safe->previewPitch == pitch && safe->drag == Drag::none)
            safe->stopPreview();
    });
}

void MidiEditor::moveSelection (double beats)
{
    auto indices = selectedIndices();
    if (indices.empty())
        return;

    for (auto i : indices)
        beats = juce::jmax (beats, -content.notes[(size_t) i].beat);

    beginGesture();
    for (auto i : indices)
        content.notes[(size_t) i].beat += beats;

    commit();
}

void MidiEditor::quantizeSelection()
{
    auto indices = selectedIndices();

    if (indices.empty())   // rien de sélectionné : tout le clip
        for (size_t i = 0; i < content.notes.size(); ++i)
            indices.push_back ((int) i);

    if (indices.empty() || gridStep() <= 0.0)
        return;

    beginGesture();
    for (auto i : indices)
        content.notes[(size_t) i].beat = juce::jmax (0.0, snap (content.notes[(size_t) i].beat, {}));

    commit();
}

void MidiEditor::duplicateSelection()
{
    auto indices = selectedIndices();
    if (indices.empty())
        return;

    // Décalage : la durée occupée par la sélection, arrondie au pas de grille
    double first = 1.0e9, last = 0.0;
    for (auto i : indices)
    {
        first = juce::jmin (first, content.notes[(size_t) i].beat);
        last  = juce::jmax (last, content.notes[(size_t) i].beat + content.notes[(size_t) i].length);
    }

    auto step = gridStep() > 0.0 ? gridStep() : 0.25;
    auto offset = juce::jmax (step, std::ceil ((last - first) / step - 1.0e-9) * step);

    beginGesture();
    selection.assign (content.notes.size(), 0);

    for (auto i : indices)
    {
        auto copy = content.notes[(size_t) i];
        copy.beat += offset;
        content.notes.push_back (copy);
        selection.push_back (1);
    }

    commit();
}

bool MidiEditor::setVelocityAt (float x, int value, bool wholeSelection)
{
    bool changed = false;
    int touched = -1;

    for (size_t i = 0; i < content.notes.size(); ++i)
    {
        if (std::abs (beatToX (content.notes[i].beat) - x) <= 4.0f)
        {
            touched = (int) i;
            if (content.notes[i].velocity != value)
            {
                content.notes[i].velocity = value;
                changed = true;
            }
        }
    }

    // Sur une note sélectionnée : toute la sélection prend la valeur.
    if (wholeSelection && isSelected (touched))
        for (auto i : selectedIndices())
            if (content.notes[(size_t) i].velocity != value)
            {
                content.notes[(size_t) i].velocity = value;
                changed = true;
            }

    return changed;
}

void MidiEditor::startPreview (int pitch, int velocity)
{
    stopPreview();

    auto c = clip();
    auto track = engine.getShow().getTrackById (c.getTrackId());
    if (! track.isValid())
        return;

    engine.sendMidiPreview (track.getId(), juce::MidiMessage::noteOn (track.getMidiChannel(), pitch, (juce::uint8) juce::jlimit (1, 127, velocity)));
    previewPitch = pitch;
    repaint (keyboardArea());
}

void MidiEditor::stopPreview()
{
    if (previewPitch < 0)
        return;

    auto c = clip();
    auto track = engine.getShow().getTrackById (c.getTrackId());

    if (track.isValid())
        engine.sendMidiPreview (track.getId(), juce::MidiMessage::noteOff (track.getMidiChannel(), previewPitch));

    previewPitch = -1;
    repaint (keyboardArea());
}

//==============================================================================
// Mise à jour
//==============================================================================
void MidiEditor::rebuildControllerBox()
{
    // Les contrôleurs présents dans le clip sont marqués d'un point.
    std::set<int> used;
    for (auto& c : content.controls)
        used.insert (c.controller);

    auto label = [&used] (int controller)
    {
        return midi::controllerName (controller) + (used.count (controller) > 0 ? ui::text ("  ●") : juce::String());
    };

    if (controllerBox.getNumItems() == 0)
    {
        for (auto controller : commonControllers)
            controllerBox.addItem (label (controller), controllerToId (controller));

        controllerBox.addSectionHeading (ui::text ("Autres CC"));

        for (int cc = 0; cc < 128; ++cc)
            if (std::find (std::begin (commonControllers), std::end (commonControllers), cc) == std::end (commonControllers))
                controllerBox.addItem (label (cc), controllerToId (cc));

        controllerBox.setSelectedId (controllerToId (laneController), juce::dontSendNotification);
        return;
    }

    for (int controller = midi::programChange; controller < 128; ++controller)
        controllerBox.changeItemText (controllerToId (controller), label (controller));
}

void MidiEditor::clampScroll()
{
    auto c = clip();
    auto length = c.isValid() ? c.getLengthBeats() : 16.0;
    auto visible = noteArea().getWidth() / pixelsPerBeat;
    scrollBeat = juce::jlimit (0.0, juce::jmax (0.0, length + 8.0 - visible), scrollBeat);

    auto maxY = juce::jmax (0.0f, 128.0f * noteHeight - (float) noteArea().getHeight());
    scrollY = juce::jlimit (0.0f, maxY, scrollY);
}

void MidiEditor::updateScrollBars()
{
    auto c = clip();
    auto length = c.isValid() ? c.getLengthBeats() : 16.0;
    auto visible = noteArea().getWidth() / pixelsPerBeat;

    hScroll.setRangeLimits (0.0, juce::jmax (length + 8.0, visible), juce::dontSendNotification);
    hScroll.setCurrentRange (scrollBeat, visible, juce::dontSendNotification);

    vScroll.setRangeLimits (0.0, 128.0 * noteHeight, juce::dontSendNotification);
    vScroll.setCurrentRange (scrollY, noteArea().getHeight(), juce::dontSendNotification);
}

void MidiEditor::zoomAround (float x, double factor)
{
    auto anchor = xToBeat (x);
    pixelsPerBeat = juce::jlimit (8.0, 800.0, pixelsPerBeat * factor);
    scrollBeat = anchor - (double) (x - (float) keyboardWidth) / pixelsPerBeat;

    clampScroll();
    updateScrollBars();
    repaint();
}

void MidiEditor::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar == &hScroll)
        scrollBeat = newRangeStart;
    else
        scrollY = (float) newRangeStart;

    repaint();
}

void MidiEditor::timerCallback()
{
    auto s = song();
    auto c = clip();
    auto info = engine.getPlayheadInfo();
    float x = -1.0f;

    if (s.isValid() && c.isValid() && info.songIndex == engine.getShow().indexOfSong (s))
    {
        auto beat = info.beatInSong - c.getStartBeat();

        // Suivi pendant la lecture, si la tête de lecture est dans le clip
        if (info.isPlaying && drag == Drag::none && beat >= 0.0 && beat <= c.getLengthBeats())
        {
            auto px = beatToX (beat);
            auto area = noteArea();

            if (px > (float) area.getX() + (float) area.getWidth() * 0.92f || px < (float) area.getX())
            {
                scrollBeat = beat - (area.getWidth() / pixelsPerBeat) * 0.1;
                clampScroll();
                updateScrollBars();
                repaint();
            }
        }

        x = beatToX (beat);
    }

    if (x != lastPlayheadX)
    {
        auto height = controllerArea().getBottom() - toolbarHeight;
        repaint ((int) lastPlayheadX - 2, toolbarHeight, 5, height);
        lastPlayheadX = x;
        repaint ((int) x - 2, toolbarHeight, 5, height);
    }
}

void MidiEditor::resized()
{
    auto toolbar = getLocalBounds().removeFromTop (toolbarHeight).reduced (8, 6);

    zoomInButton.setBounds (toolbar.removeFromRight (28));    toolbar.removeFromRight (4);
    zoomOutButton.setBounds (toolbar.removeFromRight (28));   toolbar.removeFromRight (12);
    quantizeButton.setBounds (toolbar.removeFromRight (96));  toolbar.removeFromRight (12);
    controllerBox.setBounds (toolbar.removeFromRight (190));  toolbar.removeFromRight (4);
    laneLabel.setBounds (toolbar.removeFromRight (78));       toolbar.removeFromRight (12);
    velocitySlider.setBounds (toolbar.removeFromRight (90));  toolbar.removeFromRight (4);
    velocityLabel.setBounds (toolbar.removeFromRight (62));   toolbar.removeFromRight (12);
    gridBox.setBounds (toolbar.removeFromRight (120));        toolbar.removeFromRight (4);
    gridLabel.setBounds (toolbar.removeFromRight (48));       toolbar.removeFromRight (12);
    titleLabel.setBounds (toolbar);

    auto notes = noteArea();
    vScroll.setBounds (notes.getRight(), notes.getY(), scrollBarSize, notes.getHeight());
    hScroll.setBounds (notes.getX(), controllerArea().getBottom(), notes.getWidth(), scrollBarSize);

    if (firstLayout && notes.getWidth() > 0)
    {
        firstLayout = false;

        // Tout le clip visible, et la hauteur moyenne de ses notes au centre
        auto c = clip();
        auto length = c.isValid() ? c.getLengthBeats() : 16.0;
        pixelsPerBeat = juce::jlimit (8.0, 400.0, notes.getWidth() / (length + 1.0));
        scrollY = (float) (127 - downPitch) * noteHeight - (float) notes.getHeight() * 0.5f;
        lastNoteLength = gridStep() > 0.0 ? gridStep() : 0.25;
    }

    clampScroll();
    updateScrollBars();
}

//==============================================================================
MidiEditorWindow::MidiEditorWindow (ShowEngine& e, const juce::String& songId, const juce::String& clipId)
    : DocumentWindow (ui::text ("Éditeur MIDI"),
                      juce::Desktop::getInstance().getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                      DocumentWindow::allButtons),
      engine (e)
{
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    setResizeLimits (600, 400, 4000, 3000);
    showClip (songId, clipId);
    centreWithSize (1100, 680);
    ui::commands::attachTo (*this);   // raccourcis de jeu
    setVisible (true);

    if (auto* content = getContentComponent())
        content->grabKeyboardFocus();
}

void MidiEditorWindow::showClip (const juce::String& songId, const juce::String& clipId)
{
    auto bounds = getContentComponent() != nullptr ? getContentComponent()->getBounds() : juce::Rectangle<int> (0, 0, 1100, 680);

    auto editor = std::make_unique<MidiEditor> (engine, songId, clipId);
    editor->setSize (bounds.getWidth(), bounds.getHeight());
    editor->onClipGone = [this]
    {
        // Différé : l'éditeur ne peut pas se détruire pendant son propre rappel.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MidiEditorWindow> (this)]
        {
            if (safe != nullptr)
                safe->closeButtonPressed();
        });
    };

    auto clip = engine.getShow().getSongById (songId).getMidiClipById (clipId);
    setName (ui::text ("Éditeur MIDI · ") + clip.getName());

    setContentOwned (editor.release(), true);
    toFront (true);

    if (auto* content = getContentComponent())
        content->grabKeyboardFocus();
}

juce::String MidiEditorWindow::getClipId() const
{
    if (auto* editor = dynamic_cast<MidiEditor*> (getContentComponent()))
        return editor->getClipId();

    return {};
}

MidiEditorWindow::~MidiEditorWindow()
{
    ui::commands::detachFrom (*this);
}

void MidiEditorWindow::closeButtonPressed()
{
    if (onClose != nullptr)
        onClose();   // le propriétaire détruit la fenêtre
    else
        setVisible (false);
}
