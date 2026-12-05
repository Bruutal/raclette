#include "CrashReport.h"
#include "AppInfo.h"
#include "Translation.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <atomic>
#include <cstring>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #pragma comment (lib, "dbghelp.lib")
#endif

namespace app::crash
{
    namespace
    {
        const char* const seenKey = "crashReportsSeen";   // date (ms) du dernier rapport déjà signalé

        //======================================================================
        // Derniers événements : tampon circulaire de textes fixes, lisible sans allocation au plantage.
        constexpr int numEvents = 16, eventLength = 240;
        std::array<std::array<char, eventLength>, numEvents> events {};
        std::atomic<int> nextEvent { 0 };
        juce::SpinLock eventLock;

        juce::File reportsFolder;
        juce::String reportPrefix;

        juce::String recentEvents()
        {
            juce::String text;
            auto last = nextEvent.load();

            for (int i = juce::jmax (0, last - numEvents); i < last; ++i)
            {
                const auto& e = events[(size_t) (i % numEvents)];
                text << "  " << juce::String::fromUTF8 (e.data(), (int) strnlen (e.data(), eventLength)) << "\n";
            }

            return text.isEmpty() ? juce::String ("  -\n") : text;
        }

       #if JUCE_WINDOWS
        juce::String describeException (EXCEPTION_POINTERS* info)
        {
            if (info == nullptr || info->ExceptionRecord == nullptr)
                return "Exception: ?\n";

            auto* record = info->ExceptionRecord;
            juce::String text;
            text << "Exception: 0x" << juce::String::toHexString ((juce::int64) record->ExceptionCode).paddedLeft ('0', 8)
                 << " at 0x" << juce::String::toHexString ((juce::pointer_sized_int) record->ExceptionAddress);

            // Module (exe ou DLL de plugin) où a eu lieu la faute : souvent la réponse à « qui a planté ? »
            HMODULE module = nullptr;
            if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    (LPCWSTR) record->ExceptionAddress, &module) && module != nullptr)
            {
                wchar_t path[MAX_PATH] = {};
                GetModuleFileNameW (module, path, MAX_PATH);
                text << " (" << juce::String (path) << " +0x"
                     << juce::String::toHexString ((juce::pointer_sized_int) record->ExceptionAddress - (juce::pointer_sized_int) module) << ")";
            }

            if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
                text << "\nAccess violation: " << (record->ExceptionInformation[0] == 0 ? "read" : record->ExceptionInformation[0] == 1 ? "write" : "execute")
                     << " at 0x" << juce::String::toHexString ((juce::pointer_sized_int) record->ExceptionInformation[1]);

            return text + "\n";
        }

        void writeMinidump (const juce::File& file, EXCEPTION_POINTERS* info)
        {
            auto handle = CreateFileW (file.getFullPathName().toWideCharPointer(), GENERIC_WRITE, 0, nullptr,
                                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle == INVALID_HANDLE_VALUE)
                return;

            MINIDUMP_EXCEPTION_INFORMATION exception {};
            exception.ThreadId = GetCurrentThreadId();
            exception.ExceptionPointers = info;
            exception.ClientPointers = FALSE;

            auto type = (MINIDUMP_TYPE) (MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
            MiniDumpWriteDump (GetCurrentProcess(), GetCurrentProcessId(), handle, type,
                               info != nullptr ? &exception : nullptr, nullptr, nullptr);
            CloseHandle (handle);
        }
       #endif

        void handleCrash (void* platformInfo)
        {
            static std::atomic<bool> handling { false };
            if (handling.exchange (true))
                return;   // plantage pendant le rapport : on s'arrête là

            auto base = reportsFolder.getChildFile (reportPrefix + juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S"));

            juce::String text;
            text << app::name() << " " << JUCE_APPLICATION_VERSION_STRING
                #if JUCE_DEBUG
                 << " (Debug)"
                #endif
                 << "\n" << juce::Time::getCurrentTime().toString (true, true, true, true) << "\n"
                 << juce::SystemStats::getOperatingSystemName() << ", " << juce::SystemStats::getCpuModel()
                 << ", " << juce::SystemStats::getMemorySizeInMegabytes() << " MB\n\n";

           #if JUCE_WINDOWS
            auto* info = static_cast<EXCEPTION_POINTERS*> (platformInfo);
            text << describeException (info) << "\n";
            writeMinidump (base.withFileExtension ("dmp"), info);
           #else
            text << "Signal: " << (int) (juce::pointer_sized_int) platformInfo << "\n\n";
           #endif

            text << "Recent events:\n" << recentEvents() << "\n"
                 << "Stack:\n" << juce::SystemStats::getStackBacktrace();

            base.withFileExtension ("txt").replaceWithText (text);
        }
    }

    //==========================================================================
    juce::File folder()   { return app::dataFolder().getChildFile ("Crashes"); }

    void install()
    {
        reportsFolder = folder();
        reportsFolder.createDirectory();
        reportPrefix = juce::File::createLegalFileName (app::name()) + "_";

        juce::SystemStats::setApplicationCrashHandler (handleCrash);
    }

    void note (const juce::String& event)
    {
        auto line = juce::Time::getCurrentTime().formatted ("%H:%M:%S  ") + event;

        const juce::SpinLock::ScopedLockType lock (eventLock);
        auto& slot = events[(size_t) (nextEvent.load() % numEvents)];
        slot.fill (0);
        line.copyToUTF8 (slot.data(), (size_t) eventLength - 1);
        ++nextEvent;
    }

    void reportPreviousCrash (juce::Component* parent)
    {
        auto* settings = app::settings();
        if (settings == nullptr)
            return;

        juce::File newest;
        for (const auto& entry : juce::RangedDirectoryIterator (folder(), false, "*.txt"))
            if (newest == juce::File() || entry.getModificationTime() > newest.getLastModificationTime())
                newest = entry.getFile();

        if (newest == juce::File())
            return;

        auto time = newest.getLastModificationTime().toMilliseconds();
        if (time <= (juce::int64) settings->getValue (seenKey, "0").getLargeIntValue())
            return;

        settings->setValue (seenKey, juce::String (time));
        settings->saveIfNeeded();

        auto message = app::name() + rc::tr (" s'est arrêté brutalement lors de la dernière session. Un rapport a été enregistré :") + "\n\n"
                     + newest.getFullPathName() + "\n\n"
                     + rc::tr ("Pour aider à trouver la cause, joignez le .txt (et le .dmp sous Windows) à votre signalement.");

        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, rc::tr ("Plantage"), message,
                                            rc::tr ("Ouvrir le dossier"), rc::tr ("Fermer"), parent,
                                            juce::ModalCallbackFunction::create ([newest] (int result)
        {
            if (result == 1)
                newest.revealToUser();
        }));
    }
}
