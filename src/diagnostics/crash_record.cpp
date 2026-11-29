#include <diagnostics/crash_record.hpp>
#include <diagnostics/log_directory.hpp>
#include <diagnostics/build_identity.hpp>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <shlobj.h>
#include <windows.h>
#if defined(_DEBUG)
#include <crtdbg.h>
#include <dbghelp.h>
// Debug only: a crash record that names the function and line is worth the loader import on the diagnostic build, and
// the release binary keeps the raw module+offset lines instead.
#pragma comment(lib, "dbghelp.lib")
#endif

namespace diagnostics
{
namespace
{
constexpr const char* build_configuration = VESTA_JOURNAL_CONFIGURATION;
constexpr std::size_t path_capacity = 1024;
constexpr LONGLONG record_limit = 16 * 1024;

wchar_t g_path[path_capacity];
std::atomic_flag g_recording = ATOMIC_FLAG_INIT;
LPTOP_LEVEL_EXCEPTION_FILTER g_previous{};

// Hand-rolled formatting: no CRT locks or heap inside a possibly damaged process.
struct line_buffer
{
    char data[384];
    std::size_t size{};
    void text(const char* value) noexcept
    {
        while (*value && size < sizeof(data) - 1)
            data[size++] = *value++;
    }
    void hex(std::uint64_t value) noexcept
    {
        text("0x");
        char digits[16];
        int count = 0;
        do
        {
            digits[count++] = "0123456789ABCDEF"[value & 0xF];
            value >>= 4;
        } while (value && count < 16);
        while (count && size < sizeof(data) - 1)
            data[size++] = digits[--count];
    }
};

std::terminate_handler g_previous_terminate{};

void append_record(const char* data, const std::size_t size) noexcept
{
    const HANDLE file =
        ::CreateFileW(g_path, FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                      OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    LARGE_INTEGER length{};
    if (::GetFileSizeEx(file, &length) && length.QuadPart > record_limit)
    {
        // Keep the record bounded: the newest crash replaces older history.
        LARGE_INTEGER zero{};
        ::SetFilePointerEx(file, zero, nullptr, FILE_BEGIN);
        ::SetEndOfFile(file);
    }
    DWORD written{};
    ::WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr);
    ::CloseHandle(file);
}

// A record built in a fixed buffer, for the paths that run with no room for allocation: terminate may be the heap's
// fault, so the writer below uses nothing but this array and the Win32 calls already used by the SEH filter.
struct abort_record
{
    char data[4096];
    std::size_t size{};
    void text(const char* value) noexcept
    {
        while (*value && size < sizeof(data) - 1)
            data[size++] = *value++;
    }
    void hex(std::uint64_t value) noexcept
    {
        text("0x");
        char digits[16];
        int count = 0;
        do
        {
            digits[count++] = "0123456789ABCDEF"[value & 0xF];
            value >>= 4;
        } while (value && count < 16);
        while (count && size < sizeof(data) - 1)
            data[size++] = digits[--count];
    }
    void dec(std::uint32_t value) noexcept
    {
        char digits[10];
        int count = 0;
        do
        {
            digits[count++] = static_cast<char>('0' + value % 10);
            value /= 10;
        } while (value && count < 10);
        while (count && size < sizeof(data) - 1)
            data[size++] = digits[--count];
    }
    void newline() noexcept
    {
        if (size < sizeof(data) - 1)
            data[size++] = '\n';
    }
    // "at <module>+0x<offset>": the offset is what the PDB needs, and the basename keeps the user's folders out.
    void frame(void* address) noexcept
    {
        if (address == nullptr)
            return;
        text("at ");
        HMODULE module{};
        wchar_t name[MAX_PATH];
        DWORD length = 0;
        if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 static_cast<LPCWSTR>(address), &module))
            length = ::GetModuleFileNameW(module, name, MAX_PATH);
        if (length == 0 || length >= MAX_PATH)
        {
            text("unknown");
            newline();
            return;
        }
        DWORD start = length;
        while (start && name[start - 1] != L'\\' && name[start - 1] != L'/')
            --start;
        for (DWORD i = start; i < length && size < sizeof(data) - 32; ++i)
            data[size++] = name[i] < 0x80 ? static_cast<char>(name[i]) : '?';
        text("+");
        hex(reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(module));
        newline();
    }
};

#if defined(_DEBUG)
// The offsets above are only readable with the PDB and a tool. This reads the same PDB the build wrote next to the
// executable, so the record names the failing function, file and line by itself. DbgHelp is single-threaded and may
// need the heap, so the writer takes the lock only when it is free: a second thread leaves its raw offsets instead of
// waiting on a thread that may be the one aborting. Frames and their text are written before this runs, so anything
// here failing still leaves the offsets behind.
void append_symbols(void* const* frames, const DWORD count) noexcept
{
    static SRWLOCK lock = SRWLOCK_INIT;
    static bool symbols_ready = false;
    static bool symbols_tried = false;
    if (count == 0 || g_path[0] == L'\0' || !::TryAcquireSRWLockExclusive(&lock))
        return;
    const auto process = ::GetCurrentProcess();
    if (!symbols_tried)
    {
        symbols_tried = true;
        ::SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_NO_PROMPTS |
                        SYMOPT_FAIL_CRITICAL_ERRORS);
        symbols_ready = ::SymInitializeW(process, nullptr, TRUE) != FALSE;
    }
    if (symbols_ready)
    {
        for (DWORD index = 0; index < count; ++index)
        {
            const auto address = reinterpret_cast<DWORD64>(frames[index]);
            if (address == 0)
                continue;
            abort_record out;
            out.text("sym ");
            out.hex(static_cast<std::uint64_t>(address));
            alignas(SYMBOL_INFOW) unsigned char storage[sizeof(SYMBOL_INFOW) + 512 * sizeof(wchar_t)]{};
            auto* entry = reinterpret_cast<SYMBOL_INFOW*>(storage);
            entry->SizeOfStruct = sizeof(SYMBOL_INFOW);
            entry->MaxNameLen = 512;
            DWORD64 offset = 0;
            if (::SymFromAddrW(process, address, &offset, entry) != FALSE)
            {
                out.text(" ");
                for (DWORD i = 0; entry->Name[i] != L'\0' && i < entry->MaxNameLen && out.size < sizeof(out.data) - 48;
                     ++i)
                    out.data[out.size++] = entry->Name[i] < 0x80 ? static_cast<char>(entry->Name[i]) : '?';
                if (offset != 0)
                {
                    out.text("+");
                    out.hex(offset);
                }
            }
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof(line);
            DWORD line_offset = 0;
            if (::SymGetLineFromAddr64(process, address, &line_offset, &line) != FALSE && line.FileName != nullptr)
            {
                // Basename only, like the frames: the source path carries the user's folders.
                const char* base = line.FileName;
                for (const char* at = line.FileName; *at != '\0'; ++at)
                {
                    if (*at == '\\' || *at == '/')
                        base = at + 1;
                }
                out.text(" ");
                out.text(base);
                out.text(":");
                out.dec(static_cast<std::uint32_t>(line.LineNumber));
            }
            out.newline();
            append_record(out.data, out.size);
        }
    }
    ::ReleaseSRWLockExclusive(&lock);
}
#endif

// std::terminate is called directly when an exception leaves a noexcept function or a joinable thread is destroyed,
// so the SEH filter never runs and the abort used to leave nothing behind at all. The exception, when one is in
// flight, is reported with the frames that led to it.
[[noreturn]] void terminate_handler() noexcept
{
    if (g_path[0] != L'\0')
    {
        abort_record out;
        out.text("abort version=" VESTA_JOURNAL_VERSION " build=" VESTA_JOURNAL_REVISION " config=");
        out.text(build_configuration);
        out.text(" kind=terminate");
        if (auto exception = std::current_exception(); exception != nullptr)
        {
            try
            {
                std::rethrow_exception(exception);
            }
            catch (const std::exception& error)
            {
                out.text(" what=");
                out.text(error.what());
            }
            catch (...)
            {
                out.text(" what=<non-standard>");
            }
        }
        out.newline();
        void* frames[24]{};
        const auto count = ::CaptureStackBackTrace(2, static_cast<DWORD>(std::size(frames)), frames, nullptr);
        for (DWORD index = 0; index < count; ++index)
            out.frame(frames[index]);
        append_record(out.data, out.size);
#if defined(_DEBUG)
        append_symbols(frames, count);
#endif
    }
    if (g_previous_terminate != nullptr)
        g_previous_terminate();
    std::abort();
}

#if defined(_DEBUG)
// Reports still go to the CRT (dialog and all); this only copies the text, which names the assertion, file and line,
// into the log first. Returning 0 leaves the CRT's own handling untouched.
int __cdecl report_hook(const int type, char* message, int* result)
{
    if (message != nullptr && message[0] != '\0' && g_path[0] != L'\0')
    {
        abort_record out;
        out.text("reported type=");
        out.hex(static_cast<std::uint64_t>(type));
        out.text(" text=");
        for (const char* character = message; *character != '\0' && out.size < sizeof(out.data) - 2; ++character)
            out.data[out.size++] = (*character == '\n' || *character == '\r') ? ' ' : *character;
        out.newline();
        // The text alone says only "abort() has been called". The frames below the report name the code that asked
        // for it, which is the whole difference between guessing and knowing.
        void* frames[24]{};
        const auto count = ::CaptureStackBackTrace(0, static_cast<DWORD>(std::size(frames)), frames, nullptr);
        for (DWORD index = 0; index < count; ++index)
            out.frame(frames[index]);
        append_record(out.data, out.size);
        append_symbols(frames, count);
    }
    if (result != nullptr)
        *result = 0;
    return 0;
}
#endif

LONG WINAPI filter(EXCEPTION_POINTERS* info) noexcept
{
    if (!g_recording.test_and_set())
    {
        line_buffer line;
        line.text("crash version=" VESTA_JOURNAL_VERSION " build=" VESTA_JOURNAL_REVISION " config=");
        line.text(build_configuration);
        line.text(" code=");
        const auto* record = info ? info->ExceptionRecord : nullptr;
        line.hex(record ? record->ExceptionCode : 0);
        line.text(" module=");
        HMODULE module{};
        const auto address = record ? record->ExceptionAddress : nullptr;
        wchar_t name[MAX_PATH];
        DWORD length = 0;
        if (address &&
            ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 static_cast<LPCWSTR>(address), &module))
            length = ::GetModuleFileNameW(module, name, MAX_PATH);
        if (length && length < MAX_PATH)
        {
            // Basename only, ASCII only: directories can contain the user name.
            DWORD start = length;
            while (start && name[start - 1] != L'\\' && name[start - 1] != L'/')
                --start;
            for (DWORD i = start; i < length && line.size < sizeof(line.data) - 32; ++i)
            {
                const char c = name[i] < 0x80 ? static_cast<char>(name[i]) : '?';
                line.data[line.size++] = c;
            }
            line.text(" offset=");
            line.hex(reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(module));
        }
        else
            line.text("unknown offset=0x0");
        line.text("\n");
        append_record(line.data, line.size);
    }
    return g_previous ? g_previous(info) : EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

void install_abort_recorder() noexcept
{
    try
    {
        if (g_path[0] == L'\0')
            return;
        g_previous_terminate = std::set_terminate(&terminate_handler);
#if defined(_DEBUG)
        _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, &report_hook);
#endif
    }
    catch (...)
    {
    }
}

bool take_previous_crash(const std::filesystem::path& directory) noexcept
{
    try
    {
        auto target = directory;
        if (target.empty())
        {
            target = default_logs_directory();
            if (target.empty())
                return false;
        }
        std::error_code failure;
        const auto current = target / L"crash.log";
        const auto size = std::filesystem::file_size(current, failure);
        if (failure || size == 0)
            return false;
        return ::MoveFileExW(current.c_str(), (target / L"crash.previous.log").c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    }
    catch (...)
    {
        return false;
    }
}

bool install_crash_recorder(const std::filesystem::path& directory) noexcept
{
    try
    {
        auto target = directory;
        if (target.empty())
        {
            target = default_logs_directory();
            if (target.empty())
                return false;
        }
        std::error_code failure;
        std::filesystem::create_directories(target, failure);
        if (failure)
            return false;
        const auto file = (target / L"crash.log").native();
        if (file.size() >= path_capacity)
            return false;
        for (std::size_t i = 0; i < file.size(); ++i)
            g_path[i] = file[i];
        g_path[file.size()] = L'\0';
        g_previous = ::SetUnhandledExceptionFilter(filter);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
} // namespace diagnostics
