//
// Main.cpp
//

#include "pch.h"
#include "../../External/Engine/Framework/Game.h"
#include "Factory/ActorFactory.h"
#include "Scene/GameScene/GameScene.h"
#include "Scene/TutorialScene/TutorialScene.h"
#include "Scene/TitleScene/TitleScene.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui_impl_win32.h"
#endif

using namespace DirectX;

#ifdef __clang__
#pragma clang diagnostic ignored "-Wcovered-switch-default"
#pragma clang diagnostic ignored "-Wswitch-enum"
#endif

#pragma warning(disable : 4061)

namespace
{
    std::unique_ptr<Game> g_game;
}

LPCWSTR g_szAppName = L"Dual";

LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
void ExitGame() noexcept;

// Indicates to hybrid graphics systems to prefer the discrete part by default
extern "C"
{
    __declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#if HEIN_WITH_EDITOR
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif
// ウインドウスタイル
#define WS_MYSTYLE ( WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX )

// Entry point
/**
 * @brief The WinMain function is the entry point for the application.
 * It initializes COM, sets up input devices (Keyboard, Mouse), creates the main
 * game window, initializes the Game instance, registers scenes, and runs the 
 * primary Windows message loop. 
 */
int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    if (!XMVerifyCPUSupport())
        return 1;

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
        return 1;

    // Normalize asset working directory to Dual project root where Resources directory resides
    WCHAR exePathBuffer[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePathBuffer, MAX_PATH);
    std::wstring exeDir = std::filesystem::path(exePathBuffer).parent_path().wstring();
    const std::wstring candidatePaths[] = {
        exeDir,
        exeDir + L"\\..\\..\\Dual",
        exeDir + L"\\..\\Dual",
        std::filesystem::current_path().wstring(),
        std::filesystem::current_path().wstring() + L"\\Dual"
    };

    std::error_code ec;
    for (const auto& path : candidatePaths)
    {
        if (std::filesystem::exists(path + L"\\Resources"))
        {
            std::filesystem::current_path(path, ec);
            break;
        }
    }

    // キーボード
    std::unique_ptr<Keyboard> keyboard = std::make_unique<Keyboard>();

    // マウス
    std::unique_ptr<Mouse> mouse = std::make_unique<Mouse>();

    g_game = std::make_unique<Game>();

    try
    {
        // Register class and create window
        {
            // Register class
            WNDCLASSEXW wcex = {};
            wcex.cbSize = sizeof(WNDCLASSEXW);
            wcex.style = CS_HREDRAW | CS_VREDRAW;
            wcex.lpfnWndProc = WndProc;
            wcex.hInstance = hInstance;
            wcex.hIcon = LoadIconW(hInstance, L"IDI_ICON");
            wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wcex.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            wcex.lpszClassName = L"Direct3D_Win32_GameWindowClass";
            wcex.hIconSm = LoadIconW(wcex.hInstance, L"IDI_ICON");
            if (!RegisterClassExW(&wcex))
                return 1;

            // Create window
            int w, h;
            g_game->GetDefaultSize(w, h);

            RECT rc = { 0, 0, static_cast<LONG>(w), static_cast<LONG>(h) };

            AdjustWindowRect(&rc, WS_MYSTYLE, FALSE);

            HWND hwnd = CreateWindowExW(0, L"Direct3D_Win32_GameWindowClass", g_szAppName, WS_MYSTYLE,
                CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top,
                nullptr, nullptr, hInstance,
                g_game.get());
            // TODO: Change to CreateWindowExW(WS_EX_TOPMOST, L"Direct3D_Win32_GameWindowClass", g_szAppName, WS_POPUP,
            // to default to fullscreen.

            if (!hwnd)
                return 1;

            // マウスにウインドウハンドルを設定
            mouse->SetWindow(hwnd);

            ShowWindow(hwnd, nCmdShow);
            // TODO: Change nCmdShow to SW_SHOWMAXIMIZED to default to fullscreen.

            GetClientRect(hwnd, &rc);

            g_game->Initialize(hwnd, rc.right - rc.left, rc.bottom - rc.top);

            // Standalone game boots cleanly in pure runtime mode with zero editor overlay
            g_game->SetEditorApplication(false);

            // Register game reflection components
            HEIN::ActorFactory::RegisterGameComponents();

            // Register game scenes. The Game class uses a string-based mapping to instantiate these scenes when requested.
            g_game->RegisterScene<HEIN::TitleScene>("TitleScene");
            g_game->RegisterScene<HEIN::TutorialScene>("TutorialScene");
            g_game->RegisterScene<GameScene>("GameScene");

            // Load the initial scene
            g_game->LoadScene("TitleScene");
        }

        // Main message loop
        MSG msg = {};
        while (WM_QUIT != msg.message)
        {
            if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            else
            {
                g_game->Tick();
            }
        }

        g_game.reset();

        return static_cast<int>(msg.wParam);
    }
    catch (const std::exception& e)
    {
        FILE* fp = nullptr;
        fopen_s(&fp, "crash_log.txt", "w");
        if (fp)
        {
            fprintf(fp, "Crash: %s\n", e.what());
            fclose(fp);
        }
        g_game.reset();
        return -1;
    }
}

// Windows procedure
/**
 * @brief WndProc handles all window messages dispatched to the main game window.
 * It processes system events like resizing, moving, activation, and passes input
 * events (keyboard, mouse) to their respective handlers. It also integrates ImGui
 * for UI processing.
 */
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
#if HEIN_WITH_EDITOR
    if (ImGui_ImplWin32_WndProcHandler(hWnd, message, wParam, lParam))
    {
        return true;
    }
#endif

    static bool s_in_sizemove = false;
    static bool s_in_suspend = false;
    static bool s_minimized = false;
    static bool s_fullscreen = false;
    // TODO: Set s_fullscreen to true if defaulting to fullscreen.

    auto game = reinterpret_cast<Game*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));

    switch (message)
    {
    case WM_CREATE:
        if (lParam)
        {
            auto params = reinterpret_cast<LPCREATESTRUCTW>(lParam);
            SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(params->lpCreateParams));
        }
        break;

    case WM_PAINT:
        if (s_in_sizemove && game)
        {
            game->Tick();
        }
        else
        {
            PAINTSTRUCT ps;
            std::ignore = BeginPaint(hWnd, &ps);
            EndPaint(hWnd, &ps);
        }
        break;

    case WM_DISPLAYCHANGE:
        if (game)
        {
            game->OnDisplayChange();
        }
        break;

    case WM_MOVE:
        if (game)
        {
            game->OnWindowMoved();
        }
        break;

    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED)
        {
            if (!s_minimized)
            {
                s_minimized = true;
                if (!s_in_suspend && game)
                    game->OnSuspending();
                s_in_suspend = true;
            }
        }
        else if (s_minimized)
        {
            s_minimized = false;
            if (s_in_suspend && game)
                game->OnResuming();
            s_in_suspend = false;
        }
        else if (!s_in_sizemove && game)
        {
            game->OnWindowSizeChanged(LOWORD(lParam), HIWORD(lParam));
        }
        break;

    case WM_ENTERSIZEMOVE:
        s_in_sizemove = true;
        break;

    case WM_EXITSIZEMOVE:
        s_in_sizemove = false;
        if (game)
        {
            RECT rc;
            GetClientRect(hWnd, &rc);

            game->OnWindowSizeChanged(rc.right - rc.left, rc.bottom - rc.top);
        }
        break;

    case WM_GETMINMAXINFO:
        if (lParam)
        {
            auto info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = 320;
            info->ptMinTrackSize.y = 200;
        }
        break;

    case WM_ACTIVATEAPP:
        Keyboard::ProcessMessage(message, wParam, lParam);
        Mouse::ProcessMessage(message, wParam, lParam);
        if (game)
        {
            if (wParam)
            {
                game->OnActivated();
            }
            else
            {
                game->OnDeactivated();
            }
        }
        break;

    case WM_POWERBROADCAST:
        switch (wParam)
        {
        case PBT_APMQUERYSUSPEND:
            if (!s_in_suspend && game)
                game->OnSuspending();
            s_in_suspend = true;
            return TRUE;

        case PBT_APMRESUMESUSPEND:
            if (!s_minimized)
            {
                if (s_in_suspend && game)
                    game->OnResuming();
                s_in_suspend = false;
            }
            return TRUE;

        default:
            break;
        }
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    case WM_SYSKEYDOWN:
        if (wParam == VK_RETURN && (lParam & 0x60000000) == 0x20000000)
        {
            // Implements the classic ALT+ENTER fullscreen toggle
            if (s_fullscreen)
            {
                SetWindowLongPtr(hWnd, GWL_STYLE, WS_MYSTYLE);
                SetWindowLongPtr(hWnd, GWL_EXSTYLE, 0);

                int width = 800;
                int height = 600;
                if (game)
                    game->GetDefaultSize(width, height);

                ShowWindow(hWnd, SW_SHOWNORMAL);

                RECT rc{};
                AdjustWindowRect(&rc, WS_MYSTYLE, FALSE);
                SetWindowPos(hWnd, HWND_TOP, 0, 0, width + rc.right - rc.left, height + rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);

            }
            else
            {
                SetWindowLongPtr(hWnd, GWL_STYLE, WS_POPUP);
                SetWindowLongPtr(hWnd, GWL_EXSTYLE, WS_EX_TOPMOST);

                SetWindowPos(hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);

                ShowWindow(hWnd, SW_SHOWMAXIMIZED);
            }

            s_fullscreen = !s_fullscreen;
        }
        Keyboard::ProcessMessage(message, wParam, lParam);
        break;

    case WM_MENUCHAR:
        // Suppress default system error beep for unmatched mnemonic/accelerator keystrokes
        return MAKELRESULT(0, MNC_CLOSE);
    
    case WM_ACTIVATE:
        Keyboard::ProcessMessage(message, wParam, lParam);
        Mouse::ProcessMessage(message, wParam, lParam);
        break;

    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        Keyboard::ProcessMessage(message, wParam, lParam);
        break;

    case WM_INPUT:
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_MOUSEHOVER:
        Mouse::ProcessMessage(message, wParam, lParam);
        break;

    default:
        break;
    }

    return DefWindowProc(hWnd, message, wParam, lParam);
}

// Exit helper
void ExitGame() noexcept
{
    PostQuitMessage(0);
}
