#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>

namespace diagnostics
{
// Documents\PASTA\logs, or %TEMP%\vesta\logs when Documents is unavailable. Creates the folder through the shared
// storage resolver so the journal and the application logging agree. Empty only if neither location exists.
[[nodiscard]] std::filesystem::path default_logs_directory();

// Removes the oldest files named `prefix`, digits, `suffix` until `keep` are left, at most `at_once` per call so a
// large backlog never holds up the caller. The digits are a time stamp. Nothing else in the folder is touched.
void keep_newest_files(const std::filesystem::path& directory, std::wstring_view prefix, std::wstring_view suffix,
                       std::size_t keep, std::size_t at_once) noexcept;

// Call before appending to a log: past `limit` bytes it becomes "<name>.previous.log", replacing the one before.
void roll_log(const std::filesystem::path& file, std::uintmax_t limit) noexcept;
} // namespace diagnostics
