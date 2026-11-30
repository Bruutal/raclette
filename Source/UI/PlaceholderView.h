#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Vue provisoire : titre + liste des fonctionnalités prévues. */
class PlaceholderView : public juce::Component
{
public:
    PlaceholderView (juce::String titleToShow, juce::StringArray plannedFeatures)
        : title (std::move (titleToShow)), features (std::move (plannedFeatures)) {}

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced (32);
        auto textColour = findColour (juce::Label::textColourId);

        g.setColour (textColour);
        g.setFont (juce::Font (juce::FontOptions (24.0f).withStyle ("Bold")));
        g.drawText (title, area.removeFromTop (36), juce::Justification::centredLeft);

        area.removeFromTop (8);
        g.setColour (textColour.withAlpha (0.7f));
        g.setFont (juce::Font (juce::FontOptions (15.0f)));

        for (auto& feature : features)
            g.drawText ("-  " + feature, area.removeFromTop (26), juce::Justification::centredLeft);
    }

private:
    juce::String      title;
    juce::StringArray features;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaceholderView)
};
