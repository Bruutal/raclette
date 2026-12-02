#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../App/AppInfo.h"
#include "../Engine/ShowEngine.h"
#include "Commands.h"
#include "Strings.h"

/**
    Mode Live : affichage plein écran pour la scène.

      - en grand : la chanson en cours, sa partie, la position, le tempo ;
      - la partie suivante et le nombre de mesures avant elle ;
      - la chanson suivante de la setlist ;
      - une timeline des parties qui défile, la tête de lecture fixe au centre ;
      - les pulsations de la mesure (la première accentuée).

    Tous les raccourcis restent actifs. F11 (par défaut) ou le bouton en haut à droite en sort.
*/
class LiveView : public juce::Component,
                 private juce::Timer
{
public:
    explicit LiveView (ShowEngine& e) : engine (e)
    {
        exitButton.setButtonText (ui::text ("Quitter le mode Live"));
        exitButton.setWantsKeyboardFocus (false);
        exitButton.onClick = [] { ui::commands::invoke (ui::commands::toggleLive); };
        addAndMakeVisible (exitButton);

        setWantsKeyboardFocus (true);
        startTimerHz (60);
    }

    void resized() override
    {
        exitButton.setBounds (getWidth() - 200, 12, 188, 30);
    }

    void paint (juce::Graphics& g) override
    {
        auto bg = juce::Colour (0xff101216);
        g.fillAll (bg);

        auto info = engine.getPlayheadInfo();
        auto& show = engine.getShow();
        auto song = info.songIndex >= 0 ? show.getSong (info.songIndex) : rc::Song();
        auto area = getLocalBounds().reduced (32, 24);
        auto h = (float) getHeight();

        // --- Setlist ---------------------------------------------------------------
        auto top = area.removeFromTop ((int) (h * 0.05f));
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.setFont (juce::Font (juce::FontOptions (h * 0.03f)));
        g.drawText (info.setlistEntry >= 0 ? juce::String (info.setlistEntry + 1) + " / " + juce::String (info.setlistSize)
                                           : ui::text ("Hors setlist"),
                    top, juce::Justification::centredLeft);

        g.setColour (info.isPlaying ? juce::Colour (0xff66bb6a) : juce::Colour (0xffef5350));
        g.drawText (info.isPlaying ? ui::text ("▶ Lecture") : ui::text ("■ Arrêt"),
                    top.withTrimmedRight (220), juce::Justification::centredRight);

        if (! song.isValid())
        {
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.setFont (juce::Font (juce::FontOptions (h * 0.06f)));
            g.drawText (ui::text ("Aucune chanson"), area, juce::Justification::centred);
            return;
        }

        // --- Chanson en cours ---------------------------------------------------------
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (h * 0.12f).withStyle ("Bold")));
        g.drawFittedText (song.getName(), area.removeFromTop ((int) (h * 0.15f)), juce::Justification::centred, 1, 0.5f);

        auto partColour = info.partIndex >= 0 ? colourOf (info.partIndex) : juce::Colours::grey;
        g.setColour (partColour.brighter (0.4f));
        g.setFont (juce::Font (juce::FontOptions (h * 0.075f).withStyle ("Bold")));
        g.drawFittedText (info.partName.isNotEmpty() ? info.partName : juce::String(),
                          area.removeFromTop ((int) (h * 0.1f)), juce::Justification::centred, 1, 0.6f);

        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (juce::Font (juce::FontOptions (h * 0.05f)));
        g.drawText (ui::text ("Mes. ") + juce::String (info.bar + 1) + "." + juce::String ((int) info.beat + 1)
                      + ui::text ("     ") + juce::String (info.tempo, 1) + " BPM"
                      + ui::text ("     ") + juce::String (info.numerator) + "/" + juce::String (info.denominator),
                    area.removeFromTop ((int) (h * 0.07f)), juce::Justification::centred);

        // --- Pulsations de la mesure -----------------------------------------------------
        paintPulses (g, area.removeFromTop ((int) (h * 0.06f)), info);

        // --- Ensuite : partie suivante, chanson suivante ---------------------------------
        auto next = area.removeFromTop ((int) (h * 0.08f));
        g.setFont (juce::Font (juce::FontOptions (h * 0.04f)));

        auto nextPart = nextPartText (song, info);

        if (info.loopStatus.isNotEmpty())
            nextPart = info.loopStatus + (info.loopPending != 0 ? juce::String() : ui::text ("  ·  ") + nextPart);

        g.setColour (info.loopPending != 0 ? juce::Colour (0xffffb74d) : juce::Colours::white.withAlpha (0.75f));
        g.drawText (nextPart, next.removeFromLeft (next.getWidth() / 2), juce::Justification::centredLeft);

        g.setColour (juce::Colour (0xff4fc3f7));
        g.drawText (ui::text ("Chanson suivante : ") + nextSongName (info), next, juce::Justification::centredRight);

        // --- Timeline des parties --------------------------------------------------------
        area.removeFromTop ((int) (h * 0.02f));
        paintTimeline (g, area, song, info);
    }

private:
    static juce::Colour colourOf (int partIndex)
    {
        static const juce::Colour colours[] = {
            juce::Colour (0xff5c6bc0), juce::Colour (0xff26a69a), juce::Colour (0xffef6c00),
            juce::Colour (0xffab47bc), juce::Colour (0xff66bb6a), juce::Colour (0xffec407a)
        };
        return colours[partIndex % juce::numElementsInArray (colours)];
    }

    void paintPulses (juce::Graphics& g, juce::Rectangle<int> area, const ShowEngine::PlayheadInfo& info)
    {
        auto count = juce::jlimit (1, 16, info.numerator);
        auto size = juce::jmin ((float) area.getHeight() * 0.8f, (float) area.getWidth() / (float) (count * 2));
        auto total = size * (float) count + size * 0.6f * (float) (count - 1);
        auto x = (float) area.getCentreX() - total / 2.0f;
        auto current = (int) info.beat;

        for (int i = 0; i < count; ++i)
        {
            auto r = juce::Rectangle<float> (x, (float) area.getCentreY() - size / 2.0f, size, size);
            auto lit = info.isPlaying && i == current;
            auto colour = i == 0 ? juce::Colour (0xffffb74d) : juce::Colour (0xff4fc3f7);

            g.setColour (lit ? colour : colour.withAlpha (0.18f));
            g.fillEllipse (r);
            x += size * 1.6f;
        }
    }

    juce::String nextPartText (const rc::Song& song, const ShowEngine::PlayheadInfo& info)
    {
        for (int i = 0; i < song.getNumParts(); ++i)
        {
            auto part = song.getPart (i);

            if (part.getBar() > info.bar && part.getBar() < song.getLengthBars())
            {
                auto bars = part.getBar() - info.bar;
                return ui::text ("Ensuite : ") + part.getName() + ui::text ("  ·  dans ") + juce::String (bars)
                         + (bars > 1 ? ui::text (" mesures") : ui::text (" mesure"));
            }
        }

        auto barsLeft = song.getLengthBars() - info.bar;
        return ui::text ("Fin de la chanson dans ") + juce::String (barsLeft) + (barsLeft > 1 ? ui::text (" mesures") : ui::text (" mesure"));
    }

    juce::String nextSongName (const ShowEngine::PlayheadInfo& info)
    {
        auto& show = engine.getShow();

        if (info.setlistEntry < 0)
            return ui::text ("—");

        if (info.setlistEntry + 1 >= show.getSetlistSize())
            return ui::text ("fin du set");

        auto next = show.getSetlistSong (info.setlistEntry + 1);
        return next.isValid() ? next.getName() : juce::String ("?");
    }

    void paintTimeline (juce::Graphics& g, juce::Rectangle<int> bounds, const rc::Song& song, const ShowEngine::PlayheadInfo& info)
    {
        auto area = bounds.toFloat();
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (area, 8.0f);

        auto timeline = song.getTimeline();
        auto songEnd = song.getLengthInBeats();
        auto centre = area.getCentreX();

        // Environ 8 mesures de part et d'autre de la tête de lecture
        auto pixelsPerBeat = (double) (area.getWidth() / 2.0f) / (8.0 * juce::jmax (1.0, timeline.beatsPerBarAt (info.bar)));
        auto beatToX = [&] (double beat) { return centre + (float) ((beat - info.beatInSong) * pixelsPerBeat); };

        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (bounds);

        // Parties
        auto partsArea = area.reduced (0.0f, area.getHeight() * 0.12f);
        auto numParts = song.getNumParts();

        for (int i = 0; i < numParts; ++i)
        {
            auto part = song.getPart (i);
            auto start = timeline.barToBeat (part.getBar());
            auto end = i + 1 < numParts ? timeline.barToBeat (song.getPart (i + 1).getBar()) : songEnd;
            auto x1 = beatToX (start), x2 = beatToX (end);

            if (x2 < area.getX() || x1 > area.getRight())
                continue;

            auto r = juce::Rectangle<float> (x1 + 2.0f, partsArea.getY(), juce::jmax (2.0f, x2 - x1 - 4.0f), partsArea.getHeight());
            auto current = i == info.partIndex;

            g.setColour (colourOf (i).withAlpha (current ? 0.95f : 0.55f));
            g.fillRoundedRectangle (r, 10.0f);

            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (juce::jmin (r.getHeight() * 0.3f, 48.0f)).withStyle ("Bold")));

            // Le nom reste visible tant qu'une partie du bloc est à l'écran
            auto label = r.reduced (16.0f, 0.0f);
            label.setX (juce::jmax (label.getX(), area.getX() + 16.0f));
            g.drawFittedText (part.getName(), label.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        }

        // Mesures
        g.setFont (juce::Font (juce::FontOptions (area.getHeight() * 0.09f)));
        auto firstBar = juce::jmax (0, timeline.beatToBarBeat (juce::jmax (0.0, info.beatInSong)).bar - 12);

        for (int bar = firstBar; bar <= song.getLengthBars(); ++bar)
        {
            auto x = beatToX (timeline.barToBeat (bar));
            if (x > area.getRight())
                break;

            g.setColour (juce::Colours::white.withAlpha (0.25f));
            g.fillRect (x, area.getY(), 1.0f, area.getHeight() * 0.1f);
            g.fillRect (x, area.getBottom() - area.getHeight() * 0.1f, 1.0f, area.getHeight() * 0.1f);

            if (bar < song.getLengthBars())
            {
                g.setColour (juce::Colours::white.withAlpha (0.45f));
                g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, area.getY(), 60.0f, area.getHeight() * 0.11f),
                            juce::Justification::centredLeft);
            }
        }

        // Après la fin de la chanson
        auto endX = beatToX (songEnd);
        if (endX < area.getRight())
        {
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (endX, area.getY(), area.getRight(), area.getBottom()));
        }

        // Tête de lecture, fixe au centre
        g.setColour (juce::Colour (0xffff5252));
        g.fillRect (centre - 1.5f, area.getY(), 3.0f, area.getHeight());
    }

    void timerCallback() override   { repaint(); }

    ShowEngine& engine;
    juce::TextButton exitButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveView)
};

//==============================================================================
/** Fenêtre plein écran du mode Live. */
class LiveWindow : public juce::DocumentWindow
{
public:
    explicit LiveWindow (ShowEngine& engine)
        : DocumentWindow (app::name() + " Live", juce::Colour (0xff101216), 0)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (0);
        setContentOwned (new LiveView (engine), false);
        ui::commands::attachTo (*this);

        setVisible (true);
        juce::Desktop::getInstance().setKioskModeComponent (this, false);

        if (auto* content = getContentComponent())
            content->grabKeyboardFocus();
    }

    ~LiveWindow() override
    {
        juce::Desktop::getInstance().setKioskModeComponent (nullptr, false);
        ui::commands::detachFrom (*this);
    }

    void closeButtonPressed() override   { ui::commands::invoke (ui::commands::toggleLive); }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveWindow)
};
