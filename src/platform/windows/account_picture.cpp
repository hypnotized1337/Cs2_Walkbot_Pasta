#include <stdafx.hpp>
#include <platform/windows/account_picture.hpp>

#include <sddl.h>

#include <filesystem>
#include <fstream>

namespace platform::windows
{
namespace
{
[[nodiscard]] std::wstring account_sid()
{
    HANDLE token{};
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token))
        return {};
    alignas(TOKEN_USER) std::array<std::byte, sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE> buffer{};
    DWORD size{};
    std::wstring result{};
    if (::GetTokenInformation(token, TokenUser, buffer.data(), static_cast<DWORD>(buffer.size()), &size))
    {
        LPWSTR text{};
        if (::ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER*>(buffer.data())->User.Sid, &text))
        {
            result = text;
            ::LocalFree(text);
        }
    }
    ::CloseHandle(token);
    return result;
}
} // namespace

std::vector<std::uint8_t> read_account_picture()
{
    const auto sid = account_sid();
    if (sid.empty())
        return {};
    const auto key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\" + sid;
    // The avatar is drawn at 20 to 40 pixels without mipmaps, so a picture close to that size stays the cleanest.
    for (const auto* value : {L"Image48", L"Image64", L"Image96", L"Image40", L"Image192"})
    {
        std::array<wchar_t, 1024> path{};
        auto bytes = static_cast<DWORD>(sizeof(path));
        if (::RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), value, RRF_RT_REG_SZ, nullptr, path.data(), &bytes) !=
            ERROR_SUCCESS)
            continue;
        std::error_code error{};
        const std::filesystem::path file{path.data()};
        const auto length = std::filesystem::file_size(file, error);
        if (error || length == 0 || length > 4u * 1024u * 1024u)
            continue;
        std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
        std::ifstream stream{file, std::ios::binary};
        if (stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
            return data;
    }
    return {};
}
} // namespace platform::windows
