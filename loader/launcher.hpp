#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace loader
{
struct failure
{
    std::wstring status;
    std::wstring detail;
};

// progress percentage, short status line, detail line
using progress_report = std::function<void(int, std::wstring, std::wstring)>;

// Passed to the loader when it restarts after replacing itself, so one start can never update twice in a row.
inline constexpr wchar_t k_updated_argument[] = L"-updated";

struct prepare_result
{
    std::optional<failure> problem;
    bool restart_loader = false; // the loader replaced its own file; call restart_updated_loader() and exit
    bool warning = false;        // PASTA can be loaded, but something about the update did not work
    std::vector<std::wstring> notes; // what changed, one entry per bullet point; only after installing a new PASTA
    std::wstring notes_page;         // the GitHub page of that release; may be empty
};

// Checks the public GitHub release feed, updates this loader when `update_loader` allows it, and installs pasta.exe in
// Documents\PASTA when the local copy is missing or older. Every download has to match the checksum GitHub publishes.
// A private repository cannot be read anonymously; in that case an existing local copy is still usable.
[[nodiscard]] prepare_result prepare(const std::atomic<bool>& cancelled, const progress_report& report,
                                     bool update_loader);

// Starts the loader that replaced this one. The caller exits afterwards; on failure the old loader is put back.
[[nodiscard]] bool restart_updated_loader(std::wstring& error);

// Opens a page in the user's browser with the user's normal rights, not the loader's administrator rights.
void open_page(const std::wstring& url);

// Whether a pasta.exe is available to start without updating.
[[nodiscard]] bool has_installed_copy();

// The steps launch() works through. Its progress reaches the matching percentage only when that step is really done.
inline constexpr std::array k_launch_step_done{25, 64, 84, 100}; // Steam, game, game modules, PASTA

// Starts Steam and Counter-Strike 2 when needed, waits for the modules Vesta attaches to, then starts the installed
// pasta.exe from Documents\PASTA (or the legacy copy next to the loader) and makes sure it stays open. The loader is
// elevated, but what it starts gets normal rights unless Steam or the game is elevated too. This is a launcher, not an
// injector: Vesta remains an external process.
[[nodiscard]] std::optional<failure> launch(const std::atomic<bool>& cancelled, const progress_report& report);
} // namespace loader
