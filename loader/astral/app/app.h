#pragma once
#include <d3d11.h>
#include <string>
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

struct ViewState {
    Phase phase = Phase::idle;
    std::wstring status;
    std::wstring detail;
    int progress = 0;
    bool cancelling = false;
    std::wstring idleStatus; // last update check result, kept on the launcher row
    std::wstring idleDetail;
    Notice idleNotice = Notice::none;
};

struct Actions {
    bool load = false;
    bool cancel = false;
    bool close = false;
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
    void requestClose() { m_closing = true; }
    bool closeRequested() const { return m_closing; }
    bool finished() const { return m_closing && m_closeT >= 1.f; }
    float fadeAlpha() const { return m_fadeIn * m_fade; }

private:
    void screenIdle(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenUpdate(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenLaunch(const core::Rect& body, const ViewState& state, Actions& actions);
    void screenSuccess(const core::Rect& body, const ViewState& state);
    void screenFailure(const core::Rect& body, const ViewState& state, Actions& actions);
    void cancelButton(const core::Rect& body, const ViewState& state, Actions& actions);
    void drawFooter(const core::Rect& panel, Phase phase);

    Assets m_assets;
    core::Rect m_panel;
    float m_successT = 0.f;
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
