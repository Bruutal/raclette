#pragma once

#include "../App/AppEngine.h"
#include "Strings.h"

/** Scan et liste des plugins VST3 (et AU sur macOS).
    La liste est mémorisée dans les réglages de l'application (AudioEngine). */
class PluginsView : public juce::Component
{
public:
    explicit PluginsView (AppEngine& e)
        : pluginList (e.getPluginFormatManager(),
                      e.getKnownPluginList(),
                      e.getDeadMansPedalFile(),
                      &e.getSettings(),
                      true)
    {
        info.setText (ui::text ("Cliquez sur Options… puis « Scan for new or updated … plugins ». "
                                "Chaque plugin est examiné dans un processus à part : s'il plante ou gèle (plus d'une "
                                "minute), l'application continue et le met sur liste noire."),
                      juce::dontSendNotification);

        // Le scan attend le processus d'examen : sur un thread à part, l'interface reste fluide.
        pluginList.setNumberOfThreadsForScanning (1);
        info.setColour (juce::Label::textColourId,
                        findColour (juce::Label::textColourId).withAlpha (0.7f));

        addAndMakeVisible (info);
        addAndMakeVisible (pluginList);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        info.setBounds (area.removeFromTop (44));
        area.removeFromTop (8);
        pluginList.setBounds (area);
    }

private:
    juce::Label               info;
    juce::PluginListComponent pluginList;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginsView)
};
