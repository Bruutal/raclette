#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/ShowEngine.h"
#include "Strings.h"
#include "Theme.h"
#include "Icons.h"
#include "ClickSettingsView.h"
#include "Commands.h"

/** Transport et navigation live : chansons, parties, lecture, clic, position. */
class TransportBar : public juce::Component,
                     private juce::Timer
{
public:
    explicit TransportBar (ShowEngine& e) : engine (e)
    {
        for (auto* b : { &prevSongButton, &prevPartButton, &playButton, &nextPartButton, &nextSongButton })
            addAndMakeVisible (b);

        addAndMakeVisible (clickButton);
        addAndMakeVisible (recordButton);
        addAndMakeVisible (panicButton);
        addAndMakeVisible (liveButton);

        ui::icons::set (prevSongButton, "skip-back");
        ui::icons::set (prevPartButton, "step-back");
        ui::icons::set (nextPartButton, "step-forward", true);
        ui::icons::set (nextSongButton, "skip-forward", true);
        ui::icons::set (clickSettingsButton, "sliders-horizontal");
        ui::icons::set (recordButton, "circle-dot");
        ui::icons::set (panicButton, "siren");
        ui::icons::set (liveButton, "monitor-play");

        liveButton.setTooltip (ui::text ("Mode Live : affichage plein écran pour la scène"));
        liveButton.onClick = [] { ui::commands::invoke (ui::commands::toggleLive); };

        panicButton.setColour (juce::TextButton::buttonColourId, ui::theme::palette().stop.darker (0.6f));
        panicButton.setTooltip (ui::text ("Arrête et coupe tout : notes bloquées, queues de reverb / delay"));
        panicButton.onClick = [this] { engine.panic(); };

        recordButton.setClickingTogglesState (true);
        recordButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().arm);
        recordButton.setTooltip (ui::text ("Mode enregistrement : pendant la lecture, les pistes armées (R) enregistrent"));
        recordButton.onClick = [this] { engine.setRecordEnabled (recordButton.getToggleState()); };
        addAndMakeVisible (clickSettingsButton);

        clickSettingsButton.setTooltip (ui::text ("Réglages du clic"));
        clickSettingsButton.onClick = [this]
        {
            juce::CallOutBox::launchAsynchronously (std::make_unique<ClickSettingsView> (engine),
                                                    clickSettingsButton.getScreenBounds(), nullptr);
        };
        addAndMakeVisible (songLabel);
        addAndMakeVisible (positionLabel);

        prevSongButton.onClick = [this] { engine.previousSong(); };
        prevPartButton.onClick = [this] { engine.previousPart(); };
        playButton.onClick     = [this] { engine.togglePlay(); };
        nextPartButton.onClick = [this] { engine.nextPart(); };
        nextSongButton.onClick = [this] { engine.nextSong(); };
        clickButton.onClick    = [this] { engine.setClickEnabled (clickButton.getToggleState()); };

        songLabel.setFont (juce::Font (juce::FontOptions (17.0f).withStyle ("Bold")));
        positionLabel.setFont (juce::Font (juce::FontOptions (17.0f)));
        positionLabel.setJustificationType (juce::Justification::centredRight);

        // Les boutons ne prennent pas le focus : la barre d'espace reste au transport.
        for (auto* c : getChildren())
            c->setWantsKeyboardFocus (false);

        timerCallback();
        startTimerHz (20);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.3f));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);

        prevSongButton.setBounds (r.removeFromLeft (96));   r.removeFromLeft (4);
        prevPartButton.setBounds (r.removeFromLeft (84));   r.removeFromLeft (4);
        playButton.setBounds     (r.removeFromLeft (94));    r.removeFromLeft (4);
        nextPartButton.setBounds (r.removeFromLeft (84));   r.removeFromLeft (4);
        nextSongButton.setBounds (r.removeFromLeft (96));   r.removeFromLeft (12);
        clickButton.setBounds    (r.removeFromLeft (64));   r.removeFromLeft (2);
        clickSettingsButton.setBounds (r.removeFromLeft (30)); r.removeFromLeft (12);
        recordButton.setBounds   (r.removeFromLeft (70));   r.removeFromLeft (4);
        panicButton.setBounds    (r.removeFromLeft (96));   r.removeFromLeft (4);
        liveButton.setBounds     (r.removeFromLeft (70));   r.removeFromLeft (12);

        positionLabel.setBounds (r.removeFromRight (250));
        songLabel.setBounds (r);
    }

private:
    void timerCallback() override
    {
        auto info = engine.getPlayheadInfo();

        playButton.setButtonText (info.isPlaying ? "Stop" : ui::text ("Lecture"));
        ui::icons::set (playButton, info.isPlaying ? "square" : "play");
        playButton.setToggleState (info.isPlaying, juce::dontSendNotification);
        clickButton.setToggleState (engine.isClickEnabled(), juce::dontSendNotification);
        recordButton.setToggleState (engine.isRecordEnabled(), juce::dontSendNotification);

        // Enregistrement en cours : le bouton clignote
        auto recording = engine.isRecording();
        blinkTicks = recording ? blinkTicks + 1 : 0;
        auto lit = (blinkTicks / 10) % 2 == 0;   // une demi-seconde allumé, une demi-seconde éteint
        recordButton.setButtonText (recording ? ui::text ("REC") : ui::text ("Rec"));
        ui::icons::set (recordButton, recording && ! lit ? "circle" : "circle-dot");

        juce::String song;

        auto part = info.partName.isNotEmpty() ? ui::text ("   ·   ") + info.partName : juce::String();

        if (info.betweenSongs)
            song = ui::text ("Aucune chanson");
        else if (info.setlistEntry < 0)
            song = ui::text ("Écoute hors setlist   ") + info.songName + part;
        else
            song = juce::String (info.setlistEntry + 1) + "/" + juce::String (info.setlistSize)
                 + "   " + info.songName + part;

        if (info.loopStatus.isNotEmpty() && ! info.betweenSongs)
            song << "   " << info.loopStatus;

        // Sortie de boucle en attente : en orange
        songLabel.setColour (juce::Label::textColourId, info.loopPending != 0 ? ui::theme::palette().warn
                                                                               : findColour (juce::Label::textColourId));

        juce::String position = info.betweenSongs
            ? ui::text ("—")
            : ui::text ("Mes. ") + juce::String (info.bar + 1) + "." + juce::String ((int) info.beat + 1)
                + "     " + juce::String (info.tempo, 1) + " BPM"
                + "     " + juce::String (info.numerator) + "/" + juce::String (info.denominator);

        songLabel.setText (song, juce::dontSendNotification);
        positionLabel.setText (position, juce::dontSendNotification);
    }

    ShowEngine& engine;

    juce::TextButton prevSongButton { ui::text ("Chanson") },
                     prevPartButton { ui::text ("Partie") },
                     playButton     { ui::text ("Lecture") },
                     nextPartButton { ui::text ("Partie") },
                     nextSongButton { ui::text ("Chanson") };
    juce::ToggleButton clickButton  { ui::text ("Clic") };
    juce::TextButton clickSettingsButton;
    juce::TextButton recordButton { ui::text ("Rec") };
    juce::TextButton panicButton { ui::text ("Panique") };
    juce::TextButton liveButton { "Live" };
    int blinkTicks = 0;
    juce::Label songLabel, positionLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransportBar)
};
