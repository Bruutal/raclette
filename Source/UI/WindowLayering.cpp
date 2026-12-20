#include "WindowLayering.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <commctrl.h>
 #pragma comment (lib, "comctl32.lib")
 #include <map>
#endif

namespace ui::layering
{
#if JUCE_WINDOWS
    namespace
    {
        constexpr UINT_PTR nodeGuardId = 0x52434e57, ownerWatchId = 0x52434f57;   // « RCNW », « RCOW »

        HWND allowedWindow = nullptr;    // fenêtre que raise() est en train de monter
        bool ownerReordering = false;    // la fenêtre principale change de place : ses fenêtres suivent
        std::map<HWND, int> ownerUsers;  // fenêtre principale -> nombre de fenêtres de nodes rattachées

        HWND handleOf (juce::Component& c)
        {
            if (auto* peer = c.getPeer())
                return (HWND) peer->getNativeHandle();

            return nullptr;
        }

        /** Fenêtre de node : tout changement d'ordre est refusé, sauf celui demandé par raise()
            et ceux qui accompagnent la fenêtre principale (le système garde ses fenêtres au-dessus). */
        LRESULT CALLBACK nodeGuard (HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
        {
            if (message == WM_WINDOWPOSCHANGING)
            {
                auto* pos = reinterpret_cast<WINDOWPOS*> (lParam);

                if ((pos->flags & SWP_NOZORDER) == 0 && hwnd != allowedWindow && ! ownerReordering)
                    pos->flags |= SWP_NOZORDER | SWP_NOOWNERZORDER;
            }
            else if (message == WM_NCDESTROY)
            {
                RemoveWindowSubclass (hwnd, nodeGuard, id);
            }

            return DefSubclassProc (hwnd, message, wParam, lParam);
        }

        LRESULT CALLBACK ownerWatch (HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
        {
            if (message == WM_WINDOWPOSCHANGING)
            {
                if ((reinterpret_cast<WINDOWPOS*> (lParam)->flags & SWP_NOZORDER) == 0)
                    ownerReordering = true;
            }
            else if (message == WM_WINDOWPOSCHANGED)
            {
                auto result = DefSubclassProc (hwnd, message, wParam, lParam);
                ownerReordering = false;
                return result;
            }
            else if (message == WM_NCDESTROY)
            {
                RemoveWindowSubclass (hwnd, ownerWatch, id);
                ownerUsers.erase (hwnd);
            }

            return DefSubclassProc (hwnd, message, wParam, lParam);
        }
    }

    void attachNodeWindow (juce::Component& window, juce::Component& mainWindow)
    {
        auto hwnd = handleOf (window);
        auto* top = mainWindow.getTopLevelComponent();
        auto owner = top != nullptr ? handleOf (*top) : nullptr;

        if (hwnd == nullptr || owner == nullptr || hwnd == owner)
            return;

        // Fenêtre possédée : toujours au-dessus de la fenêtre principale, réduite avec elle.
        SetWindowLongPtrW (hwnd, GWLP_HWNDPARENT, (LONG_PTR) owner);
        SetWindowSubclass (hwnd, nodeGuard, nodeGuardId, 0);

        if (ownerUsers[owner]++ == 0)
            SetWindowSubclass (owner, ownerWatch, ownerWatchId, 0);
    }

    void detachNodeWindow (juce::Component& window)
    {
        auto hwnd = handleOf (window);
        if (hwnd == nullptr)
            return;

        RemoveWindowSubclass (hwnd, nodeGuard, nodeGuardId);

        auto owner = (HWND) GetWindowLongPtrW (hwnd, GWLP_HWNDPARENT);

        if (auto it = ownerUsers.find (owner); it != ownerUsers.end() && --it->second <= 0)
        {
            RemoveWindowSubclass (owner, ownerWatch, ownerWatchId);
            ownerUsers.erase (it);
        }
    }

    void raise (juce::Component& window)
    {
        const juce::ScopedValueSetter<HWND> allow (allowedWindow, handleOf (window));
        window.toFront (true);
    }
#else
    void attachNodeWindow (juce::Component&, juce::Component&)   {}
    void detachNodeWindow (juce::Component&)                     {}
    void raise (juce::Component& window)                         { window.toFront (true); }
#endif
}
