#pragma once

#include "../App/AppEngine.h"
#include "Strings.h"

/** Pilote, périphérique, fréquence, buffer, latence et charge CPU. */
class StatusBar : public juce::Component,
                  private juce::Timer
{
public:
    explicit StatusBar (AppEngine& e) : appEngine (e)
    {
        timerCallback();
        startTimerHz (2);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.3f));
        g.setColour (findColour (juce::Label::textColourId).withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText (text, getLocalBounds().reduced (8, 0), juce::Justification::centredLeft);
    }

private:
    void timerCallback() override
    {
        auto newText = buildText();

        if (newText != text)
        {
            text = newText;
            repaint();
        }
    }

    juce::String buildText()
    {
        auto& dm = appEngine.getAudioDeviceManager();
        auto* device = dm.getCurrentAudioDevice();

        if (device == nullptr)
            return ui::text ("Aucun périphérique audio actif : voir l'onglet Audio / MIDI");

        auto sampleRate = device->getCurrentSampleRate();
        auto bufferSize = device->getCurrentBufferSizeSamples();
        auto latencyMs  = sampleRate > 0.0
                            ? (device->getOutputLatencyInSamples() + bufferSize) * 1000.0 / sampleRate
                            : 0.0;

        const juce::String sep ("   |   ");

        return device->getTypeName() + sep + device->getName()
             + sep + juce::String (sampleRate, 0) + " Hz"
             + sep + juce::String (bufferSize) + ui::text (" échantillons")
             + sep + ui::text ("latence sortie ≈ ") + juce::String (latencyMs, 1) + " ms"
             + sep + "CPU " + juce::String (dm.getCpuUsage() * 100.0, 1) + " %";
    }

    AppEngine&   appEngine;
    juce::String text;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StatusBar)
};
