#pragma once
#include <filesystem>

namespace diagnostics
{
// Best-effort record of an unhandled exception: one short line in Logs/crash.log with
// the exception code, module name and module-relative offset. No stack walk, no
// symbolization, no heap use and no ordinary locks inside the handler. The exception
// is then passed on, so system crash reporting behaves as before. Nothing is sent.
//
// Call once from the process owner. An empty directory selects Documents\PASTA\logs, with the old %TEMP%\vesta\logs fallback.
// Returns false if the location could not be prepared; the process continues without it.
// Startup check: if a crash record exists, move it to crash.previous.log (replacing an older
// one) and return true, so one crash is reported once. Never throws.
[[nodiscard]] bool take_previous_crash(const std::filesystem::path& directory = {}) noexcept;

[[nodiscard]] bool install_crash_recorder(const std::filesystem::path& directory = {}) noexcept;

// Covers the aborts the SEH filter never sees because they are not exceptions: std::terminate (a noexcept violation or
// an exception nobody caught) and, in Debug, a failed assertion or CRT check. Each writes one `abort` or `reported`
// record into the same crash.log: the exception text when there is one, then the frames as module+offset lines. In Debug
// the same frames are also resolved through the PDB next to the executable into function and file:line lines, so a
// record names the failing site without a debugger. Failure to open the log is ignored; the process then continues its
// normal abort path. Never throws.
void install_abort_recorder() noexcept;
} // namespace diagnostics
