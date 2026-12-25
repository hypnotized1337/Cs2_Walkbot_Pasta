#pragma once
#include <d3d11.h>
#include <array>
#include <string>
#include <vector>
#include "app/assets.h"
#include "core/types.h"

namespace app {

enum class Phase {
    idle,
    downloading,
    running,
    success,
    failure,
};

// How the launcher should read the last update check result kept in the idle Updates row.
enum class Notice {
    none,
    ok,
    warning,
};

constexpr size_t kLaunchSteps = 4; // Steam, game, game modules, PASTA

struct ViewState {
    Phase phase = Phase::idle;
    std::wstring status;
    std::wstring detail;
    int progress = 0;
    bool cancelling = false;
    std::wstring idleStatus; // last update check result, kept on the launcher row
    std::wstring idleDetail;
    Notice idleNotice = Notice::none;
    std::vector<std::wstring> idleNotes; // what changed, after an update; may be several sentences each
    size_t step = 0;                     // the launch step being worked on; kLaunchSteps when all are done
    std::array<float, kLaunchSteps> stepSeconds = {}; // time each step took, or has taken so far
};

struct Actions {
    bool load = false;
    bool cancel = false;
    bool close = false;
    bool openNotesPage = false;
};

constexpr float kTitleBarHeight = 50.f;
constexpr float kPanelWidth = 420.f;
constexpr float kPanelHeight = 360.f;

class App {
public:
    bool init(ID3D11Device* dev, float scale);
    void shutdown();

    Actions frame(float dt, const ViewState& state);

    core::Rect panelRect() const { return m_panel; }
    void showAllNotes() { m_notesOpen = true; }
    void requestClose() { m_closing = true; }
    bool closeRequested() const { return m_closing; }
    bool finished() const { return m_closing && m_closeT >= 1.f; }
    float fadeAlpha() const { return m_fadeIn * m_fade; }

private:
    void screenIdle(const core::Rect& body, const ViewState& state, Actions& actions);
    void allNotes(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenUpdate(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenLaunch(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenSuccess(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenFailure(const core::Rect& body, const ViewState& state, Actions& actions);
    void cancelButton(const core::Rect& body, const ViewState& state, Actions& actions);
    void drawFooter(const core::Rect& panel, Phase phase);
    bool closesByItself() const { return !m_keepOpen; }

    Assets m_assets;
    core::Rect m_panel;
    float m_successT = 0.f;
    bool m_notesOpen = false;  // the home screen shows the whole list of changes
    float m_notesScroll = 0.f; // where that list is scrolled to, and where it is heading
    float m_notesTarget = 0.f;
    bool m_keepOpen = false; // the user stopped the automatic close on the success screen
    bool m_closing = false;
    float m_closeT = 0.f;
    float m_fade = 1.f;
    float m_fadeIn = 0.f;
    float m_openT = 0.f;
    Phase m_phase = Phase::idle; // the screen m_phaseT belongs to
    float m_phaseT = 0.f;        // seconds since that screen appeared
    float m_progress = 0.f;      // eased 0..1 value on screen; never moves back within a phase
};

}
