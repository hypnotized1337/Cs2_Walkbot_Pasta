#include "app/app.h"
#include "gfx/device.h"
#include "gfx/renderer.h"
#include "launcher.hpp"
#include "resources.h"
#include "ui/ui.h"

#include <windows.h>
#include <windowsx.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr wchar_t kWindowClass[] = L"PastaLoaderWindow";
constexpr wchar_t kInstanceMutex[] = L"Local\\PastaLoader.SingleInstance";
constexpr int kMargin = 26;
constexpr int kWindowWidth = (int)app::kPanelWidth + kMargin * 2;
constexpr int kWindowHeight = (int)app::kPanelHeight + kMargin * 2;

enum class load_phase {
    idle,
    updating,
    running,
    success,
    failure,
};

std::atomic<bool> g_cancel = false;
std::mutex g_state_mutex;
load_phase g_phase = load_phase::idle;
std::wstring g_status;
std::wstring g_detail;
int g_progress = 0;
bool g_cancelling = false;
bool g_update_failed = false;
std::wstring g_idle_status;
std::wstring g_idle_detail;
app::Notice g_idle_notice = app::Notice::none;
std::vector<std::wstring> g_idle_notes;
std::wstring g_notes_page;
std::array<float, app::kLaunchSteps> g_step_seconds = {};
size_t g_step = 0;
std::chrono::steady_clock::time_point g_step_started;
std::thread g_worker;
std::atomic<bool> g_restart_loader = false;
bool g_allow_loader_update = true; // set once, before the first worker starts

struct WindowState {
    HWND window = nullptr;
    app::App app;
    gfx::Device device;
    gfx::Renderer renderer;
    ui::Input input;
    bool mouseDown = false;
    bool mousePressed = false;
    bool mouseReleased = false;
    float wheel = 0.f; // notches turned since the last frame
    bool trackingMouse = false;
    bool dragging = false;
    POINT dragCursor = {};
    RECT dragWindow = {};
    bool running = true;
    float scale = 1.f;
    bool headless = false;
    bool wantShot = false;
    std::wstring shotPath;
    float shotAfter = 1.f;
    float elapsed = 0.f;
};

struct InstanceMutex {
    HANDLE handle = nullptr;
    ~InstanceMutex() {
        if (handle) CloseHandle(handle);
    }
};

WindowState* g_state = nullptr;

static_assert(loader::k_launch_step_done.size() == app::kLaunchSteps);

// Notes how long each finished launch step took. Called with the state lock held.
void advance_steps(const int progress) {
    const auto now = std::chrono::steady_clock::now();
    while (g_step < app::kLaunchSteps && progress >= loader::k_launch_step_done[g_step]) {
        g_step_seconds[g_step++] = std::chrono::duration<float>(now - g_step_started).count();
        g_step_started = now;
    }
}

void set_status(const int progress, std::wstring status, std::wstring detail) {
    const std::scoped_lock lock(g_state_mutex);
    if (g_phase != load_phase::running && g_phase != load_phase::updating) return;
    g_status = std::move(status);
    g_detail = std::move(detail);
    g_progress = std::clamp(progress, 0, 100);
    if (g_phase == load_phase::running) advance_steps(g_progress);
}

app::ViewState snapshot() {
    app::ViewState view;
    const std::scoped_lock lock(g_state_mutex);
    switch (g_phase) {
    case load_phase::idle: view.phase = app::Phase::idle; break;
    case load_phase::updating: view.phase = app::Phase::downloading; break;
    case load_phase::running: view.phase = app::Phase::running; break;
    case load_phase::success: view.phase = app::Phase::success; break;
    case load_phase::failure: view.phase = app::Phase::failure; break;
    }
    view.status = g_status;
    view.detail = g_detail;
    view.progress = g_progress;
    view.cancelling = g_cancelling;
    view.idleStatus = g_idle_status;
    view.idleDetail = g_idle_detail;
    view.idleNotice = g_idle_notice;
    view.idleNotes = g_idle_notes;
    view.step = g_step;
    view.stepSeconds = g_step_seconds;
    if (g_step < app::kLaunchSteps && g_phase == load_phase::running)
        view.stepSeconds[g_step] =
            std::chrono::duration<float>(std::chrono::steady_clock::now() - g_step_started).count();
    return view;
}

void worker_main() {
    const auto failure = loader::launch(g_cancel, set_status);

    const std::scoped_lock lock(g_state_mutex);
    if (failure && g_cancel.load(std::memory_order_relaxed)) {
        // Back to the launcher; the Updates row still shows the last update check result.
        g_phase = load_phase::idle;
        g_status.clear();
        g_detail.clear();
        g_progress = 0;
        g_cancelling = false;
        return;
    }

    g_cancelling = false;
    if (failure) {
        g_phase = load_phase::failure;
        g_status = failure->status;
        g_detail = failure->detail;
        g_progress = 0;
    } else {
        g_phase = load_phase::success;
        // launch() left the final wording: running, already running, or started but not checked.
        g_progress = 100;
    }
}

void update_worker() {
#ifdef _DEBUG
    constexpr bool release_build = false; // a development build must not replace itself with the published one
#else
    constexpr bool release_build = true;
#endif
    auto [failure, restart, warning, notes, notes_page] =
        loader::prepare(g_cancel, set_status, release_build && g_allow_loader_update);
    const bool installed = loader::has_installed_copy();

    const std::scoped_lock lock(g_state_mutex);
    if (restart) {
        g_restart_loader.store(true, std::memory_order_release); // the main loop exits and starts the new file
        return;
    }
    if (failure && g_cancel.load(std::memory_order_relaxed) && installed) {
        // Cancelling is a choice, not an error: the installed copy is still ready to load.
        g_phase = load_phase::idle;
        g_status.clear();
        g_detail.clear();
        g_progress = 0;
        g_cancelling = false;
        g_update_failed = false;
        g_idle_status = L"Update cancelled";
        g_idle_detail = L"Using installed PASTA.";
        g_idle_notice = app::Notice::warning;
        g_idle_notes.clear();
        return;
    }
    if (failure && g_cancel.load(std::memory_order_relaxed)) {
        g_phase = load_phase::failure;
        g_status = L"Update cancelled";
        g_detail = L"PASTA was not updated. Try again when ready.";
        g_progress = 0;
        g_cancelling = false;
        g_update_failed = true;
        return;
    }

    g_cancelling = false;
    if (failure) {
        g_phase = load_phase::failure;
        g_status = failure->status;
        g_detail = failure->detail;
        g_progress = 0;
        g_update_failed = true;
    } else {
        // Keep the check result for the launcher Updates row. A failed check or a download that gave up is not fatal
        // when an installed copy exists, so it returns to idle as an amber notice instead of an error screen.
        if (g_status.empty()) {
            g_idle_status.clear();
            g_idle_detail.clear();
            g_idle_notice = app::Notice::none;
        } else {
            g_idle_status = g_status;
            g_idle_detail = g_detail;
            g_idle_notice = warning ? app::Notice::warning : app::Notice::ok;
            g_idle_notes = std::move(notes);
            g_notes_page = std::move(notes_page);
        }
        g_phase = load_phase::idle;
        g_status.clear();
        g_detail.clear();
        g_progress = 0;
        g_update_failed = false;
    }
}

void start_update_check() {
    {
        const std::scoped_lock lock(g_state_mutex);
        if (g_phase == load_phase::updating || g_phase == load_phase::running) return;
    }
    if (g_worker.joinable()) g_worker.join();

    g_cancel.store(false, std::memory_order_relaxed);
    {
        const std::scoped_lock lock(g_state_mutex);
        g_phase = load_phase::updating;
        g_status = L"Checking for updates";
        g_detail = L"Contacting the PASTA release feed.";
        g_progress = 0;
        g_cancelling = false;
        g_update_failed = false;
    }
    g_worker = std::thread(update_worker);
}

void start_loading() {
    {
        const std::scoped_lock lock(g_state_mutex);
        if (g_phase == load_phase::updating || g_phase == load_phase::running) return;
    }
    if (g_worker.joinable()) g_worker.join();

    g_cancel.store(false, std::memory_order_relaxed);
    {
        const std::scoped_lock lock(g_state_mutex);
        g_phase = load_phase::running;
        g_step = 0;
        g_step_seconds = {};
        g_step_started = std::chrono::steady_clock::now();
        g_status = L"Starting PASTA";
        g_detail = L"Checking Steam and Counter-Strike 2.";
        g_progress = 0;
        g_cancelling = false;
        g_update_failed = false;
    }
    g_worker = std::thread(worker_main);
}

void request_cancel() {
    g_cancel.store(true, std::memory_order_relaxed);
    const std::scoped_lock lock(g_state_mutex);
    if (g_phase == load_phase::running || g_phase == load_phase::updating) {
        g_cancelling = true;
        g_status = g_phase == load_phase::updating ? L"Cancelling update" : L"Cancelling";
        g_detail = L"Stopping the current step.";
    }
}

// Sample times for a capture: every value but the last belongs to a finished step.
void preview_steps(const std::initializer_list<float> seconds) {
    g_step = seconds.size() - 1;
    g_step_seconds = {};
    std::copy(seconds.begin(), seconds.end(), g_step_seconds.begin());
    g_step_started = std::chrono::steady_clock::now() -
                     std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                         std::chrono::duration<float>(g_step_seconds[g_step]));
}

// Hidden test hook: `-preview <name>` fills the shared state without starting a worker, so each screen can be
// captured with `-shot`. It is never used by a normal launch.
void apply_preview(const std::wstring& name) {
    const std::scoped_lock lock(g_state_mutex);
    g_cancel.store(false, std::memory_order_relaxed);
    g_phase = load_phase::idle;
    g_status.clear();
    g_detail.clear();
    g_progress = 0;
    g_cancelling = false;
    g_update_failed = false;
    g_idle_status.clear();
    g_idle_detail.clear();
    g_idle_notice = app::Notice::none;
    g_idle_notes.clear();

    if (name == L"idle") {
        g_idle_status = L"PASTA is up to date";
        g_idle_detail = L"Build v2.1.4.";
        g_idle_notice = app::Notice::ok;
    } else if (name == L"idle-new" || name == L"idle-notes") {
        g_idle_status = L"PASTA updated";
        g_idle_detail = L"Build v2.1.4 is ready.";
        g_idle_notice = app::Notice::ok;
        g_idle_notes = { L"The loader now updates itself.",
                         L"The launch screen shows how long each step took.",
                         L"Steam and PASTA start with normal rights. Before, they got the loader's administrator "
                         L"rights.",
                         L"Settings on every page explain themselves when you rest the mouse on them.",
                         L"The menu shows its version.",
                         L"Downloads are checked before they are installed." };
        g_notes_page = L"https://github.com/hypnotized1337/Cs2_Walkbot_Pasta/releases/latest";
        if (name == L"idle-notes") g_state->app.showAllNotes();
    } else if (name == L"idle-warn") {
        g_idle_status = L"Update check failed";
        g_idle_detail = L"Using installed PASTA. The GitHub release repository must be public for automatic downloads.";
        g_idle_notice = app::Notice::warning;
    } else if (name == L"checking") {
        g_phase = load_phase::updating;
        g_status = L"Checking for updates";
        g_detail = L"Contacting the PASTA release feed.";
        g_progress = 2;
    } else if (name == L"downloading") {
        g_phase = load_phase::updating;
        g_status = L"Downloading PASTA v2.1.4";
        g_detail = L"4.4 MB of 7.0 MB\n1.9 MB/s, about 2 s left";
        g_progress = 62;
    } else if (name == L"running") {
        g_phase = load_phase::running;
        g_status = L"Waiting for Counter-Strike 2 (12s)";
        g_detail = L"Waiting for the game window.";
        g_progress = 44;
        preview_steps({ 6.f, 12.f });
    } else if (name == L"running-modules") {
        g_phase = load_phase::running;
        g_status = L"Waiting for Counter-Strike 2 to load (14s)";
        g_detail = L"Checking client.dll and the other game modules.";
        g_progress = 71;
        preview_steps({ 6.f, 21.f, 14.f });
    } else if (name == L"running-long") {
        g_phase = load_phase::running;
        g_status = L"Counter-Strike 2 is already running and the game modules are still loading";
        g_detail = L"Waiting for the game window. If the game is starting for the first time, this can take up to "
                   L"three minutes while Counter-Strike 2 loads its modules.";
        g_progress = 8;
        preview_steps({ 2.f });
    } else if (name == L"success") {
        g_phase = load_phase::success;
        g_status = L"PASTA is running";
        g_detail = L"Press Insert in game to open the menu.";
        g_progress = 100;
    } else if (name == L"failure") {
        g_phase = load_phase::failure;
        g_status = L"Could not check for PASTA updates.";
        g_detail = L"The GitHub release repository must be public for automatic downloads. Check your network "
                   L"connection, then try again.";
        g_update_failed = true;
    } else if (name == L"failure-long") {
        g_phase = load_phase::failure;
        g_status = L"Could not download PASTA.";
        g_detail = L"The update download stopped before it finished. Check the network connection, then try again. "
                   L"The GitHub release repository must be public for automatic downloads. If the problem continues, "
                   L"start PASTA manually from Documents\\PASTA.";
        g_update_failed = true;
    }
}

void update_mouse(HWND window, const LPARAM lparam) {
    if (!g_state) return;
    const POINT point = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
    const float scale = g_state->scale > 0.f ? g_state->scale : 1.f;
    g_state->input.mouse = core::Vec2((float)point.x / scale, (float)point.y / scale);

    if (!g_state->trackingMouse) {
        TRACKMOUSEEVENT track = {};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = window;
        if (TrackMouseEvent(&track)) g_state->trackingMouse = true;
    }
}

POINT screen_point(HWND window, const LPARAM lparam) {
    POINT point = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
    ClientToScreen(window, &point);
    return point;
}

LRESULT CALLBACK window_proc(const HWND window, const UINT message, const WPARAM wparam, const LPARAM lparam) {
    switch (message) {
    case WM_CLOSE:
        if (g_state) g_state->app.requestClose();
        return 0;

    case WM_DESTROY:
        if (g_state) g_state->running = false;
        PostQuitMessage(0);
        return 0;

    case WM_KEYDOWN:
        if (wparam == VK_ESCAPE && g_state) g_state->app.requestClose();
        return 0;

    case WM_LBUTTONDOWN:
        if (!g_state) return 0;
        SetCapture(window);
        g_state->mouseDown = true;
        g_state->mousePressed = true;
        update_mouse(window, lparam);
        {
            // Any part of the panel that is not a control moves the window.
            const core::Rect panel = g_state->app.panelRect();
            if (panel.contains(g_state->input.mouse) && !ui::over_control(g_state->input.mouse)) {
                g_state->dragging = true;
                g_state->dragCursor = screen_point(window, lparam);
                GetWindowRect(window, &g_state->dragWindow);
            }
        }
        return 0;

    case WM_LBUTTONUP:
        if (!g_state) return 0;
        g_state->mouseDown = false;
        g_state->mouseReleased = true;
        g_state->dragging = false;
        ReleaseCapture();
        update_mouse(window, lparam);
        return 0;

    case WM_CAPTURECHANGED:
        // Also sent when this window captures again while it already holds the capture; that is not a loss.
        if (g_state && (HWND)lparam != window) {
            g_state->dragging = false;
            g_state->mouseDown = false;
        }
        return 0;

    case WM_MOUSEMOVE:
        if (!g_state) return 0;
        update_mouse(window, lparam);
        if (g_state->dragging && (wparam & MK_LBUTTON)) {
            const POINT cursor = screen_point(window, lparam);
            const int dx = cursor.x - g_state->dragCursor.x;
            const int dy = cursor.y - g_state->dragCursor.y;
            SetWindowPos(window, nullptr, g_state->dragWindow.left + dx, g_state->dragWindow.top + dy, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;

    case WM_MOUSEWHEEL:
        if (g_state) g_state->wheel += (float)GET_WHEEL_DELTA_WPARAM(wparam) / (float)WHEEL_DELTA;
        return 0;

    case WM_MOUSELEAVE:
        if (g_state) {
            g_state->trackingMouse = false;
            g_state->input.mouse = core::Vec2(-1.f, -1.f);
        }
        return 0;

    case WM_ERASEBKGND:
        return 1;

    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool parse_command_line(std::wstring& shotPath, bool& headless, float& shotAfter, std::wstring& preview,
                        float& previewScale) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;

    bool ok = true;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-shot") == 0 && i + 1 < argc) {
            shotPath = argv[++i];
            headless = true;
        } else if (std::wcscmp(argv[i], L"-t") == 0 && i + 1 < argc) {
            wchar_t* end = nullptr;
            const double value = std::wcstod(argv[++i], &end);
            if (end && end != argv[i] && value > 0.0) shotAfter = (float)value;
        } else if (std::wcscmp(argv[i], L"-preview") == 0 && i + 1 < argc) {
            preview = argv[++i];
        } else if (std::wcscmp(argv[i], L"-scale") == 0 && i + 1 < argc) {
            const double value = std::wcstod(argv[++i], nullptr);
            if (value >= 1.0 && value <= 4.0) previewScale = (float)value;
        } else if (std::wcscmp(argv[i], loader::k_updated_argument) == 0) {
            g_allow_loader_update = false;
        }
    }

    LocalFree(argv);
    return ok;
}

void focus_existing_loader() {
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (const HWND existing = FindWindowW(kWindowClass, nullptr)) {
            ShowWindow(existing, SW_RESTORE);
            SetWindowPos(existing, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            SetForegroundWindow(existing);
            return;
        }
        Sleep(50);
    }
}

} // namespace

int WINAPI wWinMain(const HINSTANCE instance, HINSTANCE, PWSTR, const int showCommand) {
    InstanceMutex instanceMutex;
    SetLastError(ERROR_SUCCESS);
    instanceMutex.handle = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    if (instanceMutex.handle && GetLastError() == ERROR_ALREADY_EXISTS) {
        focus_existing_loader();
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) {
        MessageBoxW(nullptr, L"Could not initialize COM.", L"PASTA", MB_ICONERROR | MB_OK);
        return 1;
    }

    WindowState state;
    g_state = &state;

    std::wstring shotPath;
    std::wstring preview;
    float previewScale = 0.f;
    parse_command_line(shotPath, state.headless, state.shotAfter, preview, previewScale);
    state.wantShot = state.headless && !shotPath.empty();
    state.shotPath = shotPath;

    const HINSTANCE module = instance ? instance : GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = window_proc;
    windowClass.hInstance = module;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(module, MAKEINTRESOURCEW(IDI_PASTA));
    windowClass.hIconSm = (HICON)LoadImageW(module, MAKEINTRESOURCEW(IDI_PASTA), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass)) {
        g_state = nullptr;
        CoUninitialize();
        return 1;
    }

    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int windowWidth = kWindowWidth;
    int windowHeight = kWindowHeight;
    const int x = work.left + (work.right - work.left - windowWidth) / 2;
    const int y = work.top + (work.bottom - work.top - windowHeight) / 2;

    state.window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_APPWINDOW, kWindowClass, L"PASTA", WS_POPUP, x,
                                   y, windowWidth, windowHeight, nullptr, nullptr, module, nullptr);
    if (!state.window) {
        g_state = nullptr;
        UnregisterClassW(kWindowClass, module);
        CoUninitialize();
        return 1;
    }

    // GetDpiForSystem can still report 96 while the created window is already on a 150% monitor. Use the window's DPI
    // and render at its physical size: the layout stays in 96-DPI units, but glyphs and edges are drawn at full
    // resolution instead of being stretched.
    const UINT windowDpi = GetDpiForWindow(state.window);
    state.scale = (std::max)(1.f, (float)windowDpi / 96.f);
    if (state.headless && previewScale > 0.f) state.scale = previewScale;
    windowWidth = (int)std::lround((float)kWindowWidth * state.scale);
    windowHeight = (int)std::lround((float)kWindowHeight * state.scale);
    if (windowWidth != kWindowWidth || windowHeight != kWindowHeight) {
        const int scaledX = work.left + (work.right - work.left - windowWidth) / 2;
        const int scaledY = work.top + (work.bottom - work.top - windowHeight) / 2;
        SetWindowPos(state.window, nullptr, scaledX, scaledY, windowWidth, windowHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (!state.device.create(state.window, windowWidth, windowHeight) ||
        !state.renderer.create(state.device.dev()) || !state.app.init(state.device.dev(), state.scale)) {
        MessageBoxW(state.window, L"Could not initialize the PASTA interface.", L"PASTA", MB_ICONERROR | MB_OK);
        state.app.shutdown();
        state.renderer.destroy();
        state.device.destroy();
        DestroyWindow(state.window);
        g_state = nullptr;
        UnregisterClassW(kWindowClass, module);
        CoUninitialize();
        return 1;
    }

    // `-preview` is a test hook for `-shot` captures only. Without a capture it is ignored, so a normal launch
    // always runs the real update check.
    if (state.headless && !preview.empty()) apply_preview(preview);

    if (!state.headless) {
        ShowWindow(state.window, showCommand == SW_SHOWMINIMIZED ? SW_SHOWNORMAL : showCommand);
        UpdateWindow(state.window);
        SetForegroundWindow(state.window);
        start_update_check();
    }

    LARGE_INTEGER frequency = {};
    LARGE_INTEGER previous = {};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&previous);

    while (state.running) {
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                state.running = false;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!state.running) break;

        LARGE_INTEGER now = {};
        QueryPerformanceCounter(&now);
        float dt = 0.f;
        if (frequency.QuadPart > 0) {
            dt = (float)((double)(now.QuadPart - previous.QuadPart) / (double)frequency.QuadPart);
        }
        previous = now;
        dt = std::clamp(dt, 0.f, 0.05f);
        state.elapsed += dt;

        ui::Input input;
        input.mouse = state.input.mouse;
        input.down = state.mouseDown;
        input.pressed = state.mousePressed;
        input.released = state.mouseReleased;
        input.wheel = state.wheel;
        state.wheel = 0.f;
        state.mousePressed = false;
        state.mouseReleased = false;

        ui::newFrame(input, dt, (float)kWindowWidth, (float)kWindowHeight);
        const app::ViewState view = snapshot();
        const app::Actions actions = state.app.frame(dt, view);
        ui::endFrame();

        if (actions.load) {
            bool retry_update = false;
            {
                const std::scoped_lock lock(g_state_mutex);
                retry_update = g_update_failed;
            }
            if (retry_update) start_update_check();
            else start_loading();
        }
        if (actions.cancel) request_cancel();
        if (actions.openNotesPage) {
            std::wstring page;
            {
                const std::scoped_lock lock(g_state_mutex);
                page = g_notes_page;
            }
            loader::open_page(page);
        }
        if (actions.close) state.app.requestClose();
        if (state.app.closeRequested()) g_cancel.store(true, std::memory_order_relaxed);

        state.device.beginFrame();
        state.renderer.render(state.device.ctx(), ui::dl(), kWindowWidth, kWindowHeight, state.app.fadeAlpha(),
                              state.scale);
        state.device.present(true);

        if (state.wantShot && state.elapsed >= state.shotAfter) {
            state.device.captureBackbuffer(state.shotPath);
            state.wantShot = false;
            state.running = false;
        }
        if (state.app.finished() || g_restart_loader.load(std::memory_order_acquire)) state.running = false;
    }

    g_cancel.store(true, std::memory_order_relaxed);
    if (g_worker.joinable()) g_worker.join();

    state.app.shutdown();
    state.renderer.destroy();
    state.device.destroy();
    if (IsWindow(state.window)) DestroyWindow(state.window);
    g_state = nullptr;
    UnregisterClassW(kWindowClass, module);
    CoUninitialize();

    // Closing the window wins: the new loader is in place and simply opens next time.
    if (g_restart_loader.load(std::memory_order_acquire) && !state.app.closeRequested()) {
        if (instanceMutex.handle) CloseHandle(std::exchange(instanceMutex.handle, nullptr));
        std::wstring error;
        if (!loader::restart_updated_loader(error)) {
            const std::wstring text = L"The updated loader could not start, so the previous one was kept.\n\n" + error;
            MessageBoxW(nullptr, text.c_str(), L"PASTA", MB_ICONERROR | MB_OK);
            return 1;
        }
    }
    return 0;
}
