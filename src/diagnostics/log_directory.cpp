#include <diagnostics/log_directory.hpp>
#include <platform/windows/data_paths.hpp>
#include <platform/windows/storage.hpp>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace diagnostics
{
std::filesystem::path default_logs_directory()
{
    // Storage is initialized after the journal opens, so use its live choice once available. Before that, resolution
    // creates Documents\PASTA\logs or falls back to %TEMP%\vesta\logs if Documents is not writable.
    if (const auto& logs = platform::windows::runtime_storage::paths().logs; !logs.empty())
        return logs;
    return platform::windows::data_storage::resolve_current_user().destination.logs;
}

void keep_newest_files(const std::filesystem::path& directory, const std::wstring_view prefix,
                       const std::wstring_view suffix, const std::size_t keep, const std::size_t at_once) noexcept
{
    try
    {
        std::vector<std::pair<std::wstring, std::filesystem::path>> found;
        std::error_code error;
        for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
        {
            const auto name = it->path().filename().wstring();
            if (name.size() <= prefix.size() + suffix.size() || !name.starts_with(prefix) || !name.ends_with(suffix))
                continue;
            auto stamp = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
            std::error_code type_error;
            if (std::ranges::all_of(stamp, [](const wchar_t c) { return c >= L'0' && c <= L'9'; }) &&
                it->is_regular_file(type_error))
                found.emplace_back(std::move(stamp), it->path());
        }
        if (error || found.size() <= keep)
            return;
        // Longer numbers are later ones, equally long ones compare as text.
        std::ranges::sort(found, [](const auto& a, const auto& b)
                          { return std::pair{a.first.size(), a.first} < std::pair{b.first.size(), b.first}; });
        const auto surplus = std::min(found.size() - keep, at_once);
        for (std::size_t i = 0; i < surplus; ++i)
            std::filesystem::remove(found[i].second, error);
    }
    catch (...)
    {
        // A log that cannot be tidied up is no reason to disturb the program.
    }
}

void roll_log(const std::filesystem::path& file, const std::uintmax_t limit) noexcept
{
    try
    {
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);
        if (error || size <= limit)
            return;
        auto previous = file;
        previous.replace_extension(L".previous.log");
        std::filesystem::rename(file, previous, error);
    }
    catch (...)
    {
    }
}
} // namespace diagnostics
