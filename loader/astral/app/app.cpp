#include "app/app.h"
#include "resources.h"
#include "ui/ui.h"
#include "ui/widgets.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace ui;
using core::Col;
using core::Rect;
using core::Vec2;

namespace app {

static std::string to_utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value.data(), (int)value.size(), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string result((size_t)needed, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), (int)value.size(), result.data(), needed, nullptr, nullptr);
    return result;
}

// The draw list does not clip text to a box. Keep every line inside the card by cutting it at a character boundary
// and marking the cut with an ellipsis.
static std::string fit_text(gfx::Font& font, const std::string& text, float maxWidth) {
    if (text.empty() || maxWidth <= 0.f) return {};
    if (font.measure(text.c_str()) <= maxWidth) return text;

    const char* ellipsis = "...";
    const float ellipsisWidth = font.measure(ellipsis);
    std::string result;
    int i = 0;
    while (i < (int)text.size()) {
        gfx::Font::decode(text.c_str(), i);
        if (i <= 0) break;
        const std::string candidate = text.substr(0, (size_t)i);
        if (font.measure(candidate.c_str()) + ellipsisWidth > maxWidth) break;
        result = candidate;
    }
    return result + ellipsis;
}

// Launcher messages come from the worker and can be any length. Wrap them on spaces, hard-split a word that is wider
// than the line, and stop at `maxLines` with an ellipsis on the last line.
static std::vector<std::string> wrap_text(gfx::Font& font, const std::string& text, const float maxWidth,
                                          const int maxLines) {
    std::vector<std::string> lines;
    if (text.empty() || maxWidth <= 0.f || maxLines <= 0) return lines;

    bool truncated = false;
    std::string line;
    auto flush = [&]() {
        if (line.empty()) return;
        lines.push_back(line);
        line.clear();
    };
    auto full = [&]() { return (int)lines.size() >= maxLines; };

    size_t i = 0;
    while (i < text.size()) {
        if (full()) {
            truncated = true;
            break;
        }

        const char ch = text[i];
        if (ch == '\n') {
            ++i;
            if (!line.empty()) flush();
            else if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
            continue;
        }
        if (ch == ' ') {
            ++i;
            continue;
        }

        size_t end = i;
        while (end < text.size() && text[end] != ' ' && text[end] != '\n') ++end;
        std::string word = text.substr(i, end - i);
        i = end;

        while (!word.empty()) {
            const std::string candidate = line.empty() ? word : line + " " + word;
            if (font.measure(candidate.c_str()) <= maxWidth) {
                line = candidate;
                word.clear();
                break;
            }
            if (!line.empty()) {
                flush();
                if (full()) {
                    truncated = true;
                    break;
                }
                continue;
            }

            // One word wider than the whole line: take as many characters as fit.
            int fit = 0;
            for (int k = 0; word[k] != '\0';) {
                const int before = k;
                gfx::Font::decode(word.c_str(), k);
                if (k <= before) {
                    k = before + 1;
                    break;
                }
                if (fit > 0 && font.measure(word.substr(0, (size_t)k).c_str()) > maxWidth) break;
                fit = k;
            }
            if (fit <= 0 || fit >= (int)word.size()) {
                line = word;
                word.clear();
                break;
            }
            line = word.substr(0, (size_t)fit);
            word.erase(0, (size_t)fit);
            flush();
            if (full()) {
                truncated = true;
                break;
            }
        }
    }
    flush();

    if ((int)lines.size() > maxLines) {
        lines.resize((size_t)maxLines);
        truncated = true;
    }
    if (truncated && !lines.empty()) lines.back() = fit_text(font, lines.back() + "...", maxWidth);
    return lines;
}

static float draw_lines(gfx::Font& font, const float x, float y, const float width,
                        const std::vector<std::string>& lines, const float lineHeight, const Col& col,
                        const AlignH align = AlignH::Left) {
    for (size_t i = 0; i < lines.size(); ++i) {
        ui::text(font, Rect(x, y + (float)i * lineHeight, width, lineHeight), lines[i].c_str(), col, align,
                 AlignV::Middle);
    }
    return y + (float)lines.size() * lineHeight;
}

static bool font_resource(const int id, const void*& data, size_t& size) {
    const HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!resource) return false;

    const HGLOBAL loaded = LoadResource(nullptr, resource);
    data = loaded ? LockResource(loaded) : nullptr;
    size = SizeofResource(nullptr, resource);
    return data && size > 0;
}

bool App::init(ID3D11Device* dev, const float scale) {
    const void* semiBold = nullptr;
    size_t semiBoldSize = 0;
    const void* bold = nullptr;
    size_t boldSize = 0;
    font_resource(IDR_INTER_SEMIBOLD, semiBold, semiBoldSize);
    font_resource(IDR_INTER_BOLD, bold, boldSize);

    ui::FontData fd;
    fd.semiBold = semiBold;
    fd.semiBoldSize = semiBoldSize;
    fd.bold = bold;
    fd.boldSize = boldSize;
    if (!ui::init(dev, fd, scale)) return false;

    // Only the embedded Counter-Strike 2 icon is used by the Astral screens.
    m_assets.load(dev);
    return true;
}

void App::shutdown() {
    m_assets.unload();
    ui::shutdown();
}

constexpr float kButtonHeight = 36.f;
// Long enough to read the screen and still press Keep open.
constexpr float kCloseAfter = 5.f;

// Centred badge, title and wrapped detail: the shared layout of the update, success and failure screens.
static void centred_message(const Rect& body, const float top, const std::string& title, const std::string& detail,
                            const int detailLines) {
    Theme& t = theme();
    const std::string line = fit_text(fonts().title, title, body.w);
    ui::text(fonts().title, Rect(body.x, top, body.w, 24.f), line.c_str(), t.text, AlignH::Center);
    draw_lines(fonts().detail, body.x, top + 27.f, body.w, wrap_text(fonts().detail, detail, body.w, detailLines),
               16.f, t.textDim, AlignH::Center);
}

void App::cancelButton(const Rect& body, const ViewState& state, Actions& actions) {
    if (button("loader.cancel", Rect(body.x, body.b() - kButtonHeight, body.w, kButtonHeight),
               state.cancelling ? "Cancelling..." : "Cancel", false, !state.cancelling))
        actions.cancel = true;
}

struct NoteLines {
    std::vector<std::string> text;
    std::vector<bool> bullet; // whether the line starts a change
    bool complete = true;     // false when something was left out
};

constexpr float kNoteLine = 16.f;
constexpr float kNoteIndent = 10.f; // room for the bullet

// The changes as wrapped lines. With `room` lines it keeps to whole changes and their first sentence; with none it
// returns everything.
static NoteLines note_lines(const std::vector<std::wstring>& notes, const float width, const size_t room) {
    NoteLines result;
    for (const std::wstring& note : notes) {
        std::string text = to_utf8(note);
        if (room > 0) {
            if (const size_t end = text.find(". "); end != std::string::npos) {
                text.resize(end + 1);
                result.complete = false;
            }
        }
        const auto lines = wrap_text(fonts().detail, text, width - kNoteIndent, room > 0 ? 2 : 100);
        if (room > 0 && result.text.size() + lines.size() > room) {
            result.complete = false;
            break;
        }
        for (size_t k = 0; k < lines.size(); ++k) {
            result.text.push_back(lines[k]);
            result.bullet.push_back(k == 0);
        }
    }
    return result;
}

static void draw_notes(const NoteLines& notes, const float x, const float y, const float width) {
    draw_lines(fonts().detail, x + kNoteIndent, y, width - kNoteIndent, notes.text, kNoteLine, theme().textDim);
    for (size_t i = 0; i < notes.bullet.size(); ++i)
        if (notes.bullet[i]) dl().circle(Vec2(x + 2.5f, y + ((float)i + 0.5f) * kNoteLine), 1.6f, theme().accent);
}

static bool notes_page_link(const Rect& notice) {
    const float width = fonts().detail.measure("What's new");
    return textLink("loader.notes.page", Rect(notice.r() - 12.f - width, notice.y + 8.f, width, 22.f), "What's new",
                    AlignH::Right);
}

// The home screen with the whole list of changes, in place of the game row.
void App::allNotes(const Rect& body, const ViewState& state, Actions& actions) {
    Theme& t = theme();
    const Rect notice(body.x, body.y, body.w, body.h - kButtonHeight - 8.f);
    dl().rect(notice, t.popup.alpha(0.55f), t.radius);
    dl().border(notice.shrink(0.5f), t.border, 1.f, t.radius - 0.5f);

    const float x = notice.x + 12.f;
    const float width = notice.w - 24.f;
    ui::text(fonts().body, Rect(x, notice.y, width - 80.f, 38.f),
             fit_text(fonts().body, to_utf8(state.idleStatus), width - 80.f).c_str(), t.text);
    if (notes_page_link(notice)) actions.openNotesPage = true;

    const Rect list(x, notice.y + 36.f, width, std::floor((notice.h - 36.f - 28.f) / kNoteLine) * kNoteLine); // no half lines
    const NoteLines notes = note_lines(state.idleNotes, width - 10.f, 0);
    const float height = (float)notes.text.size() * kNoteLine;
    const float furthest = std::max(0.f, height - list.h);
    m_notesTarget = std::clamp(m_notesTarget - g().input.wheel * kNoteLine * 2.f, 0.f, furthest);
    m_notesScroll = std::clamp(core::approach(m_notesScroll, m_notesTarget, 18.f, g().dt), 0.f, furthest);
    if (std::fabs(m_notesScroll - m_notesTarget) < 0.3f) m_notesScroll = m_notesTarget;

    dl().pushClip(list);
    draw_notes(notes, x, list.y - m_notesScroll, width - 10.f);
    dl().popClip();
    if (furthest > 0.f) {
        const Rect track(list.r() - 3.f, list.y, 3.f, list.h);
        const float thumb = list.h * list.h / height;
        dl().rect(track, t.frame.alpha(0.5f), 1.5f);
        dl().rect(Rect(track.x, track.y + (track.h - thumb) * (m_notesScroll / furthest), track.w, thumb),
                  t.accent.alpha(0.8f), 1.5f);
    }

    const float less = fonts().detail.measure("Show less");
    if (textLink("loader.notes.less", Rect(x, notice.b() - 25.f, less, 20.f), "Show less", AlignH::Left)) {
        m_notesOpen = false;
        m_notesScroll = m_notesTarget = 0.f;
    }
}

void App::screenIdle(const Rect& body, const ViewState& state, Actions& actions) {
    Theme& t = theme();
    const auto loadButton = [&] {
        if (button("loader.load", Rect(body.x, body.b() - kButtonHeight, body.w, kButtonHeight), "Load PASTA", true))
            actions.load = true;
    };
    if (m_notesOpen && !state.idleNotes.empty()) {
        allNotes(body, state, actions);
        loadButton();
        return;
    }

    // Game row.
    const Rect icon(body.x, body.y, 42.f, 42.f);
    if (m_assets.cs2Icon.valid()) dl().image(m_assets.cs2Icon.srv, icon, Col(), 8.f);
    const float textX = icon.r() + 13.f;
    ui::text(fonts().title, Rect(textX, body.y, body.r() - textX, 23.f), "Counter-Strike 2", t.text);
    ui::text(fonts().detail, Rect(textX, body.y + 24.f, body.r() - textX, 16.f),
             "Starts the game if needed, then loads PASTA.", t.textDim);

    // Update notice: the last update check result stays here after the worker returns to idle.
    const bool warning = state.idleNotice == Notice::warning;
    const bool neutral = state.idleNotice == Notice::none;
    const float textW = body.w - 50.f;
    const float noticeTop = icon.b() + 16.f;
    const bool news = !state.idleNotes.empty();
    std::vector<std::string> detail;
    NoteLines notes;
    if (news) {
        // As many whole changes as fit above the button, with a line left for "Show all".
        const float room = body.b() - kButtonHeight - 8.f - noticeTop - 43.f;
        notes = note_lines(state.idleNotes, textW, (size_t)(room / kNoteLine) - 1);
    } else {
        detail = wrap_text(fonts().detail, to_utf8(state.idleDetail), textW, 3);
    }
    const size_t rows = news ? notes.text.size() + (notes.complete ? 0u : 1u) : detail.size();
    const float noticeH = 38.f + (rows == 0 ? 0.f : (float)rows * kNoteLine + 5.f);
    const Rect notice(body.x, noticeTop, body.w, noticeH);
    dl().rect(notice, t.popup.alpha(0.55f), t.radius);
    dl().border(notice.shrink(0.5f), warning ? t.warn.alpha(0.28f) : t.border, 1.f, t.radius - 0.5f);

    const Vec2 badge(notice.x + 20.f, notice.y + 19.f);
    const Col tint = neutral ? t.textDim : warning ? t.warn : t.accent;
    dl().circle(badge, 8.f, tint.alpha(0.18f));
    if (neutral) dl().circle(badge, 2.5f, tint);
    else if (warning) alertGlyph(badge, 8.f, 1.6f, tint);
    else checkGlyph(badge, 8.f, 1.6f, 1.f, tint);

    const float noticeX = notice.x + 38.f;
    const std::string status =
        neutral ? "Updates not checked" : fit_text(fonts().body, to_utf8(state.idleStatus), textW);
    ui::text(fonts().body, Rect(noticeX, notice.y, body.w - 50.f, 38.f), status.c_str(), t.text);
    if (news) {
        if (notes_page_link(notice)) actions.openNotesPage = true;
        draw_notes(notes, noticeX, notice.y + 32.f, textW);
        if (!notes.complete) {
            const std::string label =
                state.idleNotes.size() > 1 ? "Show all " + std::to_string(state.idleNotes.size()) + " changes" : "Show more";
            const float y = notice.y + 30.f + (float)notes.text.size() * kNoteLine;
            if (textLink("loader.notes.more", Rect(noticeX + kNoteIndent, y, fonts().detail.measure(label.c_str()), 20.f),
                         label.c_str(), AlignH::Left))
                m_notesOpen = true;
        }
    } else {
        draw_lines(fonts().detail, noticeX, notice.y + 32.f, textW, detail, kNoteLine, t.textDim);
    }
    loadButton();
}

void App::screenUpdate(const Rect& body, const ViewState& state, Actions& actions) {
    Theme& t = theme();
    // The worker reports the check itself as the first 6 percent and the download as the rest.
    constexpr int checkShare = 6;
    const bool downloading = state.progress > checkShare;
    const float target = core::clamp01((float)(state.progress - checkShare) / (99.f - (float)checkShare));
    m_progress = (std::max)(m_progress, core::approach(m_progress, target, 10.f, g().dt));

    const Vec2 center(body.center().x, body.y + 46.f);
    constexpr float radius = 36.f;
    ringBase(center, radius, t.accent);
    if (downloading && !state.cancelling) {
        const float start = -core::kPi * 0.5f;
        dl().arc(center, radius, 3.f, start, start + (std::max)(0.02f, m_progress) * core::kPi * 2.f, t.accent);
        const std::string percent = std::to_string((int)std::lround(m_progress * 100.f)) + "%";
        ui::text(fonts().title, Rect(center.x - radius, center.y - radius, radius * 2.f, radius * 2.f),
                 percent.c_str(), t.text, AlignH::Center);
    } else {
        spinner(center, radius, 3.f, g().time);
        // Download arrow over a tray, so the badge is not an empty circle while there is no percentage to show.
        const Col glyph = t.text.alpha(0.9f);
        dl().line(Vec2(center.x, center.y - 11.f), Vec2(center.x, center.y + 4.f), 2.4f, glyph);
        dl().line(Vec2(center.x - 6.f, center.y - 2.f), Vec2(center.x, center.y + 4.f), 2.4f, glyph);
        dl().line(Vec2(center.x + 6.f, center.y - 2.f), Vec2(center.x, center.y + 4.f), 2.4f, glyph);
        dl().line(Vec2(center.x - 9.f, center.y + 11.f), Vec2(center.x + 9.f, center.y + 11.f), 2.4f, glyph);
    }

    centred_message(body, body.y + 96.f, to_utf8(state.status.empty() ? L"Checking for updates" : state.status),
                    to_utf8(state.detail), 2);
    cancelButton(body, state, actions);
}

void App::screenLaunch(const Rect& body, const ViewState& state, Actions& actions) {
    Theme& t = theme();

    // Waits end their status in "(12s)". The checklist below times every step, so the title leaves it out.
    std::string status = to_utf8(state.status.empty() ? L"Starting PASTA" : state.status);
    if (const size_t open = status.rfind(" ("); open != std::string::npos && status.ends_with("s)")) status.resize(open);
    ui::text(fonts().title, Rect(body.x, body.y, body.w, 23.f), fit_text(fonts().title, status, body.w).c_str(),
             t.text);
    draw_lines(fonts().detail, body.x, body.y + 25.f, body.w,
               wrap_text(fonts().detail, to_utf8(state.detail), body.w, 2), 16.f, t.textDim);

    constexpr const char* steps[kLaunchSteps] = { "Open Steam", "Start Counter-Strike 2", "Load the game modules",
                                                  "Start PASTA" };
    constexpr float rowH = 24.f;
    const float listTop = body.b() - kButtonHeight - 14.f - rowH * (float)kLaunchSteps;
    for (size_t i = 0; i < kLaunchSteps; ++i) {
        const bool done = i < state.step;
        const bool current = i == state.step;
        const Rect row(body.x, listTop + (float)i * rowH, body.w, rowH);
        const Vec2 dot(row.x + 9.f, row.center().y);

        if (i + 1 < kLaunchSteps)
            dl().line(Vec2(dot.x, dot.y + 10.f), Vec2(dot.x, dot.y + rowH - 10.f), 1.f,
                      done ? t.accent.alpha(0.5f) : t.borderLight);
        if (done) {
            dl().circle(dot, 7.f, t.accent);
            checkGlyph(dot, 7.f, 1.5f, 1.f, t.ink);
        } else if (current) {
            dl().arc(dot, 6.f, 1.8f, 0.f, core::kPi * 2.f, t.accent.alpha(0.2f));
            spinner(dot, 6.f, 1.8f, g().time);
        } else {
            dl().arc(dot, 6.f, 1.2f, 0.f, core::kPi * 2.f, t.textDim.alpha(0.45f));
        }
        const Col label = current ? t.text : done ? t.textDim : t.textDim.alpha(0.65f);
        ui::text(fonts().body, Rect(row.x + 28.f, row.y, row.w - 28.f, rowH), steps[i], label);
        // Below a second there is nothing worth timing: the step was already done, as with a running game.
        if ((done || current) && state.stepSeconds[i] >= 1.f) {
            const std::string took = std::to_string((int)state.stepSeconds[i]) + "s";
            ui::text(fonts().body, row, took.c_str(), current ? t.accent : t.textDim, AlignH::Right);
        }
    }
    cancelButton(body, state, actions);
}

void App::screenSuccess(const Rect& body, const ViewState& state, Actions& actions) {
    Theme& t = theme();
    checkMark(Vec2(body.center().x, body.y + 48.f), 36.f, m_successT / 0.75f);
    centred_message(body, body.y + 98.f, to_utf8(state.status.empty() ? L"PASTA is running" : state.status),
                    to_utf8(state.detail.empty() ? L"Press Insert in game to open the menu." : state.detail), 2);

    const Rect row(body.x, body.b() - kButtonHeight, body.w, kButtonHeight);
    if (!closesByItself()) {
        if (button("loader.done", row, "Close", true)) actions.close = true;
        return;
    }
    // The bar shrinks from the centre as the auto-close timer runs down.
    const float remaining = core::clamp01(1.f - m_successT / kCloseAfter);
    const Rect track(body.center().x - 60.f, row.y - 16.f, 120.f, 3.f);
    dl().rect(track, t.frame, 1.5f);
    if (remaining > 0.02f) {
        const float w = track.w * remaining;
        dl().rect(Rect(track.center().x - w * 0.5f, track.y, w, track.h), t.accent, 1.5f);
    }
    if (button("loader.keep", row, "Keep open", false)) m_keepOpen = true;
}

void App::screenFailure(const Rect& body, const ViewState& state, Actions& actions) {
    Theme& t = theme();
    const std::string title = to_utf8(state.status.empty() ? L"Could not start PASTA" : state.status);
    const std::string detail = to_utf8(state.detail);
    const auto lines = wrap_text(fonts().detail, detail, body.w, 5);

    // Centre the block above the buttons, so a one-line failure does not leave a hole and a long one still fits.
    constexpr float radius = 24.f;
    const float blockH = radius * 2.f + 12.f + 27.f + (float)lines.size() * 16.f;
    const float buttonTop = body.b() - kButtonHeight;
    const float top = body.y + (std::max)(0.f, (buttonTop - 12.f - body.y - blockH) * 0.5f);
    const Vec2 center(body.center().x, top + radius);
    ringBase(center, radius, t.danger);
    dl().arc(center, radius, 2.4f, 0.f, core::kPi * 2.f, t.danger.alpha(0.75f));
    alertGlyph(center, radius, 3.4f, t.danger);
    centred_message(body, top + radius * 2.f + 12.f, title, detail, 5);

    const float half = (body.w - 8.f) * 0.5f;
    if (button("loader.close", Rect(body.x, buttonTop, half, kButtonHeight), "Close", false)) actions.close = true;
    if (button("loader.retry", Rect(body.x + half + 8.f, buttonTop, half, kButtonHeight), "Try again", true))
        actions.load = true;
}

void App::drawFooter(const Rect& panel, const Phase phase) {
    Theme& t = theme();
    constexpr float footerH = 32.f;
    const float top = panel.b() - footerH;
    dl().line(Vec2(panel.x + 14.f, top + 0.5f), Vec2(panel.r() - 14.f, top + 0.5f), 1.f, t.border);

    // Identity strip, as in the menu footer: plain disc, bold name, muted role suffix.
    dl().circle(Vec2(panel.x + 21.f, top + footerH * 0.5f), 6.f, Col());
    const float nameX = panel.x + 35.f;
    ui::text(fonts().name, Rect(nameX, top, 70.f, footerH), "pasta", t.text);
    ui::text(fonts().detail, Rect(nameX + fonts().name.measure("pasta") + 4.f, top, 70.f, footerH), "/ loader",
             t.textDim);

    const bool busy = phase == Phase::downloading || phase == Phase::running;
    std::string hint = busy ? "Esc to cancel and close" : "Esc to close";
    if (phase == Phase::success && closesByItself())
        hint = "Closing in " + std::to_string((int)std::ceil((std::max)(0.f, kCloseAfter - m_successT))) + "s";
    ui::text(fonts().detail, Rect(panel.x, top, panel.w - 15.f, footerH), hint.c_str(), t.textDim.alpha(0.8f),
             AlignH::Right);
}

Actions App::frame(float dt, const ViewState& state) {
    Actions actions;

    m_openT = core::clamp01(m_openT + dt / 0.26f);
    m_fadeIn = core::easeOutCubic(m_openT);
    if (m_closing) {
        m_closeT = core::clamp01(m_closeT + dt / 0.19f);
        m_fade = 1.f - m_closeT * m_closeT;
    }

    if (state.phase == Phase::success) {
        m_successT += dt;
        if (m_successT >= kCloseAfter && closesByItself() && !m_closing) requestClose();
    } else {
        m_successT = 0.f;
        m_keepOpen = false;
    }

    m_phaseT += dt;
    if (state.phase != m_phase) {
        m_phase = state.phase;
        m_phaseT = 0.f;
        m_progress = 0.f;
    }

    // The panel is a fixed size in a slightly larger transparent window, so the drop shadow has room. It slides up a
    // few pixels as it fades in, like a page arriving in the menu.
    const float rise = (1.f - m_fadeIn) * 8.f;
    m_panel = Rect(std::floor((g().width - kPanelWidth) * 0.5f),
                   std::floor((g().height - kPanelHeight) * 0.5f) + std::floor(rise), kPanelWidth, kPanelHeight);

    Theme& t = theme();
    dl().shadow(m_panel.shrink(2.f), Col(0.f, 0.f, 0.f, 0.42f), 16.f, t.radius, Vec2(0.f, 6.f));
    dl().rect(m_panel, t.window, t.radius);

    const char* section = state.phase == Phase::downloading ? "Updates"
                          : state.phase == Phase::running   ? "Launching"
                          : state.phase == Phase::success   ? "Ready"
                          : state.phase == Phase::failure   ? "Problem"
                                                            : "Loader";
    titleBar(m_panel, kTitleBarHeight, "PASTA", section, g().time);
    dl().border(m_panel.shrink(0.5f), t.borderLight, 1.f, t.radius - 0.5f);

    const Rect closeBtn(m_panel.r() - 42.f, m_panel.y + (kTitleBarHeight - 28.f) * 0.5f, 28.f, 28.f);
    if (closeButton("chrome.close", closeBtn) && !m_closing) requestClose();

    const Rect cardRect(m_panel.x + 14.f, m_panel.y + kTitleBarHeight + 12.f, m_panel.w - 28.f,
                        m_panel.h - kTitleBarHeight - 12.f - 12.f - 32.f);
    const Rect body = cardRect.shrink(14.f);
    ui::card(cardRect);

    // Each screen fades in and settles upwards, so a phase change reads as a page arriving rather than a jump cut.
    const size_t first = dl().mark();
    switch (state.phase) {
    case Phase::idle: screenIdle(body, state, actions); break;
    case Phase::downloading: screenUpdate(body, state, actions); break;
    case Phase::running: screenLaunch(body, state, actions); break;
    case Phase::success: screenSuccess(body, state, actions); break;
    case Phase::failure: screenFailure(body, state, actions); break;
    }
    const float arrived = core::easeOutCubic(m_phaseT / 0.22f);
    if (arrived < 1.f) dl().fadeFrom(first, arrived, (1.f - arrived) * 6.f);
    drawFooter(m_panel, state.phase);

    return actions;
}

}
