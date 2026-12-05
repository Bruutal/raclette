#include "App/AppEngine.h"
#include "App/CrashReport.h"
#include "UI/MainWindow.h"
#include "UI/Theme.h"
#include "Engine/PluginScanner.h"

class RacletteApplication : public juce::JUCEApplication
{
public:
    RacletteApplication() = default;

    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }

    // Une seule instance… sauf le processus de scan des plugins, lancé par l'application.
    bool moreThanOneInstanceAllowed() override
    {
        return getCommandLineParameters().contains (rc::scanning::processId);
    }

    void initialise (const juce::String& commandLine) override
    {
        // Processus de scan : pas de fenêtre, pas de moteur audio.
        auto worker = std::make_unique<rc::scanning::ScannerWorker>();

        if (worker->initialiseFromCommandLine (commandLine, rc::scanning::processId))
        {
            scannerWorker = std::move (worker);
            return;
        }

        app::crash::install();   // pas dans le processus de scan : un plugin peut y planter, c'est prévu

        appEngine  = std::make_unique<AppEngine>();

        // Thème (palette, police Inter) : avant toute fenêtre
        theme = std::make_unique<ui::theme::LookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (theme.get());
        ui::theme::setAccent (ui::theme::savedAccent());

        mainWindow = std::make_unique<MainWindow> (getApplicationName(), *appEngine);
        // Plantage précédent : signalé une fois la fenêtre en place et le show chargé, par-dessus elle
        juce::Timer::callAfterDelay (2000, [safe = juce::Component::SafePointer<juce::Component> (mainWindow.get())]
        {
            if (safe != nullptr)
                app::crash::reportPreviousCrash (safe.getComponent());
        });
    }

    void shutdown() override
    {
        // Ordre important : l'interface d'abord, le moteur ensuite.
        mainWindow.reset();
        appEngine.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        theme.reset();
        scannerWorker.reset();
    }

    void systemRequestedQuit() override                        { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    std::unique_ptr<rc::scanning::ScannerWorker> scannerWorker;
    std::unique_ptr<ui::theme::LookAndFeel> theme;
    std::unique_ptr<AppEngine>  appEngine;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (RacletteApplication)
