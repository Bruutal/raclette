#pragma once

#include "MainComponent.h"

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& name, AppEngine& engineToUse)
        : DocumentWindow (name,
                          juce::Desktop::getInstance().getDefaultLookAndFeel()
                              .findColour (juce::ResizableWindow::backgroundColourId),
                          DocumentWindow::allButtons),
          appEngine (engineToUse)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent (appEngine), true);
        setResizable (true, true);
        setResizeLimits (960, 600, 10000, 10000);

        auto savedState = appEngine.getSettings().getValue ("windowState");

        if (savedState.isEmpty() || ! restoreWindowStateFromString (savedState))
            centreWithSize (getWidth(), getHeight());

        setVisible (true);
    }

    ~MainWindow() override
    {
        appEngine.getSettings().setValue ("windowState", getWindowStateAsString());
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    AppEngine& appEngine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};
