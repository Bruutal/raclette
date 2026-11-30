#include "App/AppEngine.h"
#include "UI/MainWindow.h"
#include "Engine/PluginScanner.h"

class LiveStageApplication : public juce::JUCEApplication
{
public:
    LiveStageApplication() = default;

    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }

    // Une seule instance… sauf le processus de scan des plugins, lancé par l'application.
    bool moreThanOneInstanceAllowed() override
    {
        return getCommandLineParameters().contains (ls::scanning::processId);
    }

    void initialise (const juce::String& commandLine) override
    {
        // Processus de scan : pas de fenêtre, pas de moteur audio.
        auto worker = std::make_unique<ls::scanning::ScannerWorker>();

        if (worker->initialiseFromCommandLine (commandLine, ls::scanning::processId))
        {
            scannerWorker = std::move (worker);
            return;
        }

        appEngine  = std::make_unique<AppEngine>();
        mainWindow = std::make_unique<MainWindow> (getApplicationName(), *appEngine);
    }

    void shutdown() override
    {
        // Ordre important : l'interface d'abord, le moteur ensuite.
        mainWindow.reset();
        appEngine.reset();
        scannerWorker.reset();
    }

    void systemRequestedQuit() override                        { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    std::unique_ptr<ls::scanning::ScannerWorker> scannerWorker;
    std::unique_ptr<AppEngine>  appEngine;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (LiveStageApplication)
