#pragma once

#include "../Engine/ShowEngine.h"
#include "Strings.h"

/**
    Réglages du clic, dans une bulle ouverte depuis la barre de transport :
    son (volume, fichiers WAV du temps fort et des autres pulsations) et
    sortie MIDI (canal, notes, vélocités).

    Le son et le MIDI sont indépendants : on peut couper le son pour n'envoyer
    que des notes à un synthé. Le clic est aussi un node du graphe : sa sortie
    audio et sa sortie MIDI pourront être câblées librement dans le rack.
*/
class ClickSettingsView : public juce::Component
{
public:
    explicit ClickSettingsView (ShowEngine& e) : engine (e)
    {
        title.setText (ui::text ("Clic"), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (17.0f).withStyle ("Bold")));

        audioToggle.setButtonText (ui::text ("Son du clic"));
        audioToggle.onClick = [this] { edit ([this] (auto c) { c.setAudioEnabled (audioToggle.getToggleState()); }); };

        volume.setSliderStyle (juce::Slider::LinearBar);
        volume.setRange (-60.0, 12.0, 0.1);
        volume.setSkewFactorFromMidPoint (-12.0);
        volume.setTextValueSuffix (" dB");
        volume.setDoubleClickReturnValue (true, 0.0);
        volume.onDragStart = [this] { engine.getShow().getUndoManager().beginNewTransaction(); };
        volume.onValueChange = [this] { click().setVolumeDb (volume.getValue()); };

        setupFileRow (accentLabel, accentChoose, accentReset, true);
        setupFileRow (beatLabel, beatChoose, beatReset, false);

        midiToggle.setButtonText (ui::text ("Envoyer des notes MIDI"));
        midiToggle.onClick = [this] { edit ([this] (auto c) { c.setMidiEnabled (midiToggle.getToggleState()); }); };

        setupNumber (channel,        1, 16,  [] (auto c, int v) { c.setMidiChannel (v); });
        setupNumber (accentNote,     0, 127, [] (auto c, int v) { c.setAccentNote (v); });
        setupNumber (beatNote,       0, 127, [] (auto c, int v) { c.setBeatNote (v); });
        setupNumber (accentVelocity, 1, 127, [] (auto c, int v) { c.setAccentVelocity (v); });
        setupNumber (beatVelocity,   1, 127, [] (auto c, int v) { c.setBeatVelocity (v); });

        for (auto* l : { &volumeCaption, &accentCaption, &beatCaption, &channelCaption,
                         &notesCaption, &velocityCaption })
            addAndMakeVisible (l);

        volumeCaption.setText ("Volume", juce::dontSendNotification);
        accentCaption.setText (ui::text ("Temps fort"), juce::dontSendNotification);
        beatCaption.setText (ui::text ("Autres pulsations"), juce::dontSendNotification);
        channelCaption.setText (ui::text ("Canal MIDI"), juce::dontSendNotification);
        notesCaption.setText (ui::text ("Notes (fort / autres)"), juce::dontSendNotification);
        velocityCaption.setText (ui::text ("Vélocités (fort / autres)"), juce::dontSendNotification);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &title, &audioToggle, &volume, &midiToggle, &channel, &accentNote, &beatNote,
                 &accentVelocity, &beatVelocity })
            addAndMakeVisible (c);

        refresh();
        setSize (420, 380);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);

        auto row = [&r] (int height = 26) { auto line = r.removeFromTop (height); r.removeFromTop (6); return line; };
        auto captioned = [] (juce::Rectangle<int> line, juce::Label& caption)
        {
            caption.setBounds (line.removeFromLeft (150));
            return line;
        };

        audioToggle.setBounds (row());
        volume.setBounds (captioned (row(), volumeCaption));

        auto fileRow = [&] (juce::Label& caption, juce::Label& name, juce::Button& choose, juce::Button& reset)
        {
            auto line = captioned (row(), caption);
            reset.setBounds (line.removeFromRight (60));
            line.removeFromRight (4);
            choose.setBounds (line.removeFromRight (70));
            line.removeFromRight (4);
            name.setBounds (line);
        };

        fileRow (accentCaption, accentLabel, accentChoose, accentReset);
        fileRow (beatCaption, beatLabel, beatChoose, beatReset);

        r.removeFromTop (8);
        midiToggle.setBounds (row());
        channel.setBounds (captioned (row(), channelCaption).removeFromLeft (110));

        auto pair = [&] (juce::Label& caption, juce::Slider& a, juce::Slider& b)
        {
            auto line = captioned (row(), caption);
            a.setBounds (line.removeFromLeft (110));
            line.removeFromLeft (8);
            b.setBounds (line.removeFromLeft (110));
        };

        pair (notesCaption, accentNote, beatNote);
        pair (velocityCaption, accentVelocity, beatVelocity);
    }

private:
    rc::ClickSettings click()     { return engine.getShow().getClick(); }

    template <typename Fn>
    void edit (Fn&& change)
    {
        engine.getShow().getUndoManager().beginNewTransaction();
        change (click());
        refresh();
    }

    void setupFileRow (juce::Label& name, juce::TextButton& choose, juce::TextButton& reset, bool accent)
    {
        name.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.8f));
        choose.setButtonText (ui::text ("Choisir…"));
        reset.setButtonText (ui::text ("Défaut"));

        choose.onClick = [this, accent]
        {
            chooser = std::make_unique<juce::FileChooser> (ui::text ("Son du clic"), juce::File(),
                                                           engine.getFormatManager().getWildcardForAllFormats());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, accent] (const juce::FileChooser& fc)
                                  {
                                      auto file = fc.getResult();
                                      if (file == juce::File())
                                          return;

                                      edit ([&] (auto c)
                                      {
                                          if (accent) c.setAccentFile (file.getFullPathName());
                                          else        c.setBeatFile (file.getFullPathName());
                                      });
                                  });
        };

        reset.onClick = [this, accent]
        {
            edit ([accent] (auto c) { if (accent) c.setAccentFile ({}); else c.setBeatFile ({}); });
        };

        addAndMakeVisible (name);
        addAndMakeVisible (choose);
        addAndMakeVisible (reset);
    }

    template <typename Setter>
    void setupNumber (juce::Slider& slider, int min, int max, Setter setter)
    {
        slider.setSliderStyle (juce::Slider::IncDecButtons);
        slider.setRange (min, max, 1);
        slider.onValueChange = [this, &slider, setter]
        {
            engine.getShow().getUndoManager().beginNewTransaction();
            setter (click(), (int) slider.getValue());
        };
    }

    void refresh()
    {
        auto c = click();
        auto fileName = [] (const juce::String& path)
        {
            return path.isEmpty() ? ui::text ("(son par défaut)") : juce::File (path).getFileName();
        };

        audioToggle.setToggleState (c.isAudioEnabled(), juce::dontSendNotification);
        volume.setValue (c.getVolumeDb(), juce::dontSendNotification);
        accentLabel.setText (fileName (c.getAccentFile()), juce::dontSendNotification);
        beatLabel.setText (fileName (c.getBeatFile()), juce::dontSendNotification);

        midiToggle.setToggleState (c.isMidiEnabled(), juce::dontSendNotification);
        channel.setValue (c.getMidiChannel(), juce::dontSendNotification);
        accentNote.setValue (c.getAccentNote(), juce::dontSendNotification);
        beatNote.setValue (c.getBeatNote(), juce::dontSendNotification);
        accentVelocity.setValue (c.getAccentVelocity(), juce::dontSendNotification);
        beatVelocity.setValue (c.getBeatVelocity(), juce::dontSendNotification);
    }

    ShowEngine& engine;

    juce::Label title, accentLabel, beatLabel;
    juce::Label volumeCaption, accentCaption, beatCaption, channelCaption, notesCaption, velocityCaption;
    juce::ToggleButton audioToggle, midiToggle;
    juce::Slider volume, channel, accentNote, beatNote, accentVelocity, beatVelocity;
    juce::TextButton accentChoose, accentReset, beatChoose, beatReset;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClickSettingsView)
};
