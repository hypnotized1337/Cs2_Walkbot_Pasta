// README screenshot tool: draws the product's own menu pages and HUD panels offscreen and writes transparent PNGs.
//
//   pasta_screenshots <output folder>                 menu and overlay images
//   pasta_screenshots --review <output folder>        every tab of every page, to look over a change
//   pasta_screenshots --bmp <capture.bmp> <out.png>   converts one loader capture (see capture.ps1)
//
// It links the product's compiled objects, so an image can only show what PASTA really draws. It opens no window,
// attaches to no game, and keeps the demo settings in memory: neither the user's configs nor their registry values
// are read or written.
#include <stdafx.hpp>
#include <config/library.hpp>
#include <config/settings.hpp>
#include <config/walk_presets.hpp>
#include <features/chams/preview.hpp>
#include <features/chams/renderer.hpp>
#include <foundation/scope_exit.hpp>
#include <game/state/services.hpp>
#include <render/fonts.hpp>
#include <resources/fonts/weapons.hpp>
#include <ui/astral/fonts.hpp>
#include <ui/astral/widgets.hpp>
#include <ui/menu/internal.hpp>
#include <ui/menu/menu.hpp>
#include <ui/overlay/hud.hpp>
#include <ui/overlay/overlay.hpp>
#include <ui/presentation.hpp>

#include <imgui_impl_dx11.h>
#include <timeapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <format>
#include <functional>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace ui
{
// The friend that menu_t, overlay_t, world_sampler and config_library declare for offscreen rendering.
struct menu_render_test_access
{
    static bool attach(overlay_t& overlay, ID3D11Device* device, ID3D11DeviceContext* context)
    {
        overlay.m_device = device;
        overlay.m_context = context;
        overlay.ensure_gpu_effects();
        return overlay.load_preview_asset();
    }
    static auto& fonts(overlay_t& overlay) { return overlay.m_fonts; }
    static void show(menu_t& menu, const int page, const int group)
    {
        menu.m_open = true;
        menu.m_page = page;
        menu.m_weapon_group = -1;
        menu.m_visual_group = page == 2 ? group : 0;
        menu.m_misc_group = page == 5 ? group : 0;
    }
    static void set_config_folder(std::filesystem::path folder)
    {
        auto& library = config::library();
        library.m_folder_read = true;
        library.m_folder = std::move(folder);
    }
    static void set_spectators(std::vector<game::spectator_snapshot> spectators)
    {
        game::world().m_spectators.store(
            std::make_shared<const std::vector<game::spectator_snapshot>>(std::move(spectators)));
    }
};
} // namespace ui

namespace
{
using access = ui::menu_render_test_access;

// Two pixels per layout unit: text stays sharp on high-DPI screens and when an image is opened full size.
constexpr int k_density = 2;
constexpr int k_width = 1640; // the ESP editor needs its own room beside the centered menu
constexpr int k_height = 800;
constexpr float k_margin = 2.0f;

struct image
{
    int width{};
    int height{};
    std::vector<std::uint8_t> bgra{}; // straight alpha
};

[[nodiscard]] bool write_png(const std::filesystem::path& path, image& source)
{
    ComPtr<IWICImagingFactory> factory{};
    ComPtr<IWICStream> stream{};
    ComPtr<IWICBitmapEncoder> encoder{};
    ComPtr<IWICBitmapFrameEncode> frame{};
    auto format = GUID_WICPixelFormat32bppBGRA;
    const auto width = static_cast<UINT>(source.width);
    const auto height = static_cast<UINT>(source.height);
    const auto written =
        SUCCEEDED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA) &&
        SUCCEEDED(frame->WritePixels(height, width * 4, static_cast<UINT>(source.bgra.size()), source.bgra.data())) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    std::printf("%s  %s  %dx%d\n", written ? "ok    " : "FAILED", path.filename().string().c_str(), source.width,
                source.height);
    return written;
}

// Blending onto a clear target leaves premultiplied color; PNG wants it straight.
void unpremultiply(std::uint8_t* pixel)
{
    const int alpha = pixel[3];
    if (alpha == 0 || alpha == 255)
        return;
    for (int channel = 0; channel < 3; ++channel)
        pixel[channel] = static_cast<std::uint8_t>(std::min(255, (pixel[channel] * 255 + alpha / 2) / alpha));
}

// PASTA's surfaces are slightly see-through and sit over the game. On a white page that would wash them out, so the
// panels get a dark backing, while their soft shadows and anti-aliased edges keep fading to transparent.
void back_with_dark(std::uint8_t* pixel)
{
    constexpr float shadow = 0.45f; // at most this opaque: a shadow, left alone
    constexpr float panel = 0.80f;  // at least this opaque: a panel, made solid
    constexpr float backing = 16.0f;
    const auto alpha = static_cast<float>(pixel[3]) / 255.0f;
    const auto blend = std::clamp((alpha - shadow) / (panel - shadow), 0.0f, 1.0f);
    const auto solid = alpha + (1.0f - alpha) * blend;
    for (int channel = 0; channel < 3; ++channel)
        pixel[channel] = static_cast<std::uint8_t>(
            std::min(255.0f, static_cast<float>(pixel[channel]) + backing * (solid - alpha) + 0.5f));
    pixel[3] = static_cast<std::uint8_t>(solid * 255.0f + 0.5f);
}

// The loader writes its own window as a bottom-up 32-bit bitmap with premultiplied alpha.
[[nodiscard]] bool convert_loader_capture(const std::filesystem::path& from, const std::filesystem::path& to)
{
    std::ifstream file{from, std::ios::binary};
    BITMAPFILEHEADER header{};
    BITMAPINFOHEADER info{};
    file.read(reinterpret_cast<char*>(&header), sizeof(header));
    file.read(reinterpret_cast<char*>(&info), sizeof(info));
    if (!file || header.bfType != 0x4D42 || info.biBitCount != 32 || info.biWidth <= 0 || info.biHeight <= 0 ||
        info.biWidth > 8192 || info.biHeight > 8192)
        return false;
    image out{info.biWidth, info.biHeight, {}};
    const auto stride = static_cast<std::size_t>(out.width) * 4;
    out.bgra.resize(stride * static_cast<std::size_t>(out.height));
    for (int row = out.height - 1; row >= 0; --row)
        file.read(reinterpret_cast<char*>(out.bgra.data() + stride * static_cast<std::size_t>(row)),
                  static_cast<std::streamsize>(stride));
    if (!file)
        return false;
    for (std::size_t at = 0; at < out.bgra.size(); at += 4)
        unpremultiply(out.bgra.data() + at);
    return write_png(to, out);
}

class studio
{
public:
    explicit studio(std::filesystem::path output) : m_output(std::move(output)) {}

    [[nodiscard]] bool open()
    {
        if (FAILED(::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                       nullptr, 0, D3D11_SDK_VERSION, &m_device, nullptr, &m_context)) &&
            FAILED(::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                       nullptr, 0, D3D11_SDK_VERSION, &m_device, nullptr, &m_context)))
            return false;
        D3D11_TEXTURE2D_DESC description{k_width * k_density,       k_height * k_density, 1, 1,
                                         DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0},               D3D11_USAGE_DEFAULT,
                                         D3D11_BIND_RENDER_TARGET};
        if (FAILED(m_device->CreateTexture2D(&description, nullptr, &m_target)) ||
            FAILED(m_device->CreateRenderTargetView(m_target.Get(), nullptr, &m_view)))
            return false;
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(m_device->CreateTexture2D(&description, nullptr, &m_staging)))
            return false;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ui::menu::detail::disable_imgui_window_switcher();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        if (!ImGui_ImplDX11_Init(m_device.Get(), m_context.Get()))
            return false;
        ui::bind_presentation(m_overlay, m_menu);
        if (!access::attach(m_overlay, m_device.Get(), m_context.Get()))
            return false;

        auto& widgets = ui::astral::widgets::get();
        widgets.fonts.regular = ui::astral::add_inter_semibold(*io.Fonts, widgets.m.font_body);
        widgets.fonts.bold = ui::astral::add_inter_bold(*io.Fonts, widgets.m.font_header);
        auto& fonts = access::fonts(m_overlay);
        const auto load = [](const char* file, const float size) { return render::draw::add_font_from_file(file, size); };
        auto* regular = load("C:/Windows/Fonts/segoeui.ttf", 18.0f);
        fonts.notosans_medium_12 = fonts.esp_text_11 = fonts.menu_source_18 = regular;
        fonts.menu_regular_12 = load("C:/Windows/Fonts/segoeui.ttf", 16.0f);
        fonts.menu_semibold_13 = load("C:/Windows/Fonts/seguisb.ttf", 16.0f);
        fonts.hud_text_40 = load("C:/Windows/Fonts/segoeui.ttf", ui::hud::k_hud_font_raster_size);
        fonts.menu_brand_30 = load("C:/Windows/Fonts/segoeuib.ttf", ui::hud::k_hud_brand_size * 2.0f);
        fonts.weapons_15 = fonts.weapons_esp_15 =
            render::draw::add_font_from_memory(resources::fonts::weapons, sizeof(resources::fonts::weapons), 16.0f,
                                               render::draw::font_raster_profile::smooth);

        // The ESP editor shows the real agent model when CS2 is installed; its archive opens in the background.
        for (int wait = 0; wait < 200 && !features::chams::g_renderer.ensure_vpk(); ++wait)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!features::chams::g_renderer.ensure_vpk())
            std::puts("note    CS2 was not found: the ESP editor shows its built-in picture");
        return widgets.fonts.regular && widgets.fonts.bold;
    }

    // The agent model is unpacked while the editor is on screen. Without waiting, the picture would show the model or
    // the built-in fallback depending on how fast that went.
    void wait_for_model()
    {
        if (!features::chams::g_renderer.ensure_vpk())
            return;
        access::show(m_menu, 2, 0);
        for (int wait = 0; wait < 300 && features::chams::g_preview.hitboxes().empty(); ++wait)
        {
            menu_frames(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        if (features::chams::g_preview.hitboxes().empty())
            std::puts("note    the player model did not load: the ESP editor shows its built-in picture");
    }

    void frames(const int count, const std::function<void()>& draw)
    {
        for (int index = 0; index < count; ++index)
        {
            auto& io = ImGui::GetIO();
            io.DeltaTime = 1.0f / 60.0f;
            io.DisplaySize = {static_cast<float>(k_width), static_cast<float>(k_height)};
            io.DisplayFramebufferScale = {static_cast<float>(k_density), static_cast<float>(k_density)};
            ImGui_ImplDX11_NewFrame();
            auto& icons = ui::astral::widgets::get().icons;
            icons.collect();
            icons.build(static_cast<float>(k_density));
            ImGui::NewFrame();
            draw();
            ImGui::Render();
            constexpr float clear[4]{};
            m_context->OMSetRenderTargets(1, m_view.GetAddressOf(), nullptr);
            m_context->ClearRenderTargetView(m_view.Get(), clear);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }
    }

    void menu_frames(const int count)
    {
        frames(count, [this] { m_menu.draw(); });
    }

    void click(const ImVec2 at, const ImGuiMouseButton button)
    {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(at.x, at.y);
        menu_frames(2);
        io.AddMouseButtonEvent(button, true);
        menu_frames(2);
        io.AddMouseButtonEvent(button, false);
        menu_frames(2);
    }

    // Draws one menu page. `settings_of` opens the settings of the row at that offset from the shell's corner.
    void page(const char* name, const int page, const int group = 0, const std::optional<ImVec2> settings_of = {})
    {
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        access::show(m_menu, page, group);
        menu_frames(80);
        const auto corner = ui::menu::detail::g_menu_min;
        if (settings_of)
        {
            click(corner + *settings_of, ImGuiMouseButton_Right);
            menu_frames(40);
        }
        save(name);
        if (settings_of)
        {
            click({4.0f, 4.0f}, ImGuiMouseButton_Left);
            menu_frames(20);
        }
    }

    // The same with the pointer resting on something, long enough for its hint to appear.
    void hover(const char* name, const int page, const int group, const ImVec2 at)
    {
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        access::show(m_menu, page, group);
        menu_frames(80);
        const auto spot = ui::menu::detail::g_menu_min + at;
        ImGui::GetIO().AddMousePosEvent(spot.x, spot.y);
        menu_frames(90);
        save(name);
    }

    void overlays(const char* name)
    {
        // Interactive panels are the ones the menu lets you drag; it also gives the bomb panel its sample round.
        ::timeBeginPeriod(1);
        for (int step = 0; step < 160; ++step)
        {
            frames(1,
                   [this]
                   {
                       m_hud.draw_watermark(false);
                       m_hud.draw_spectator_list(false);
                       m_hud.draw_keybind_list(false);
                       m_hud.draw_bomb_info(true);
                       m_hud.draw_event_log(true);
                   });
            // The watermark counts the frames of the last half second, so the loop runs at a believable rate.
            std::this_thread::sleep_for(std::chrono::milliseconds(6));
        }
        ::timeEndPeriod(1);
        save(name);
    }

    [[nodiscard]] bool failed() const { return m_failed; }

private:
    // Crops to what was drawn, so every image is as large as its subject and has no empty border.
    void save(const char* name)
    {
        m_context->CopyResource(m_staging.Get(), m_target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(m_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        {
            m_failed = true;
            return;
        }
        const auto pixel = [&](const int x, const int y)
        { return static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch + x * 4; };
        int left = k_width * k_density, top = k_height * k_density, right = -1, bottom = -1;
        for (int y = 0; y < k_height * k_density; ++y)
            for (int x = 0; x < k_width * k_density; ++x)
                if (pixel(x, y)[3] > 24)
                {
                    left = std::min(left, x);
                    top = std::min(top, y);
                    right = std::max(right, x);
                    bottom = std::max(bottom, y);
                }
        if (right >= left)
        {
            const auto pad = static_cast<int>(k_margin * k_density);
            left = std::max(0, left - pad);
            top = std::max(0, top - pad);
            right = std::min(k_width * k_density - 1, right + pad);
            bottom = std::min(k_height * k_density - 1, bottom + pad);
            image out{right - left + 1, bottom - top + 1, {}};
            out.bgra.resize(static_cast<std::size_t>(out.width) * out.height * 4);
            for (int y = 0; y < out.height; ++y)
                std::memcpy(out.bgra.data() + static_cast<std::size_t>(y) * out.width * 4, pixel(left, top + y),
                            static_cast<std::size_t>(out.width) * 4);
            for (std::size_t at = 0; at < out.bgra.size(); at += 4)
            {
                back_with_dark(out.bgra.data() + at);
                unpremultiply(out.bgra.data() + at);
            }
            m_failed |= !write_png(m_output / name, out);
        }
        else
        {
            std::printf("FAILED  %s: nothing was drawn\n", name);
            m_failed = true;
        }
        m_context->Unmap(m_staging.Get(), 0);
    }

    std::filesystem::path m_output;
    ComPtr<ID3D11Device> m_device{};
    ComPtr<ID3D11DeviceContext> m_context{};
    ComPtr<ID3D11Texture2D> m_target{};
    ComPtr<ID3D11Texture2D> m_staging{};
    ComPtr<ID3D11RenderTargetView> m_view{};
    ui::overlay_t m_overlay{};
    ui::menu_t m_menu{};
    ui::hud::panels m_hud{};
    bool m_failed{};
};

[[nodiscard]] config::general_profile::screen_layout place(const config::general_profile::screen_anchor anchor,
                                                           const float x, const float y)
{
    config::general_profile::screen_layout layout{x, y};
    layout.anchor = anchor;
    layout.version = 1;
    return layout;
}

// A plausible everyday setup, so the pages show switches in use rather than a wall of empty boxes.
void apply_demo_settings()
{
    using activation = config::combat_profile::activation;
    auto& combat = config::combat_settings.global;
    combat.aimbot_enabled = true;
    combat.aimbot_activation_mode = activation::always;
    combat.triggerbot_enabled = true;
    combat.triggerbot_activation_mode = activation::always;
    combat.triggerbot_autostop = true;

    auto& player = config::visual_settings.m_player;
    player.enabled = true;
    player.activation_mode = config::visual_profile::player::always_on;

    // The model's own look keeps the skeleton and labels readable in the editor.
    config::visual_settings.m_chams.enabled = false;

    auto& general = config::general_settings;
    general.m_walk_bot.enabled = true;
    general.m_walk_bot = config::with_preset(general.m_walk_bot, config::walk_preset::medium);
    general.m_walk_bot.auto_health_shot = true;
    general.m_walk_bot.auto_weapon_switch.enabled = true;
    general.m_walk_bot.auto_rejoin = true;
    general.m_auto_stop.enabled = true;
    general.auto_accept = true;
    general.m_nade_helper.enabled = true;
    general.m_bunny_hop.enabled = true;

    // The panels sit close together here instead of in the corners of a mostly empty screen.
    using anchor = config::general_profile::screen_anchor;
    general.m_watermark.layout = place(anchor::top_left, 24.0f, 24.0f);
    general.m_keybind_list.enabled = true;
    general.m_keybind_list.layout = place(anchor::top_left, 24.0f, 78.0f);
    general.m_spectator_list.enabled = true;
    general.m_spectator_list.show_avatars = false;
    general.m_spectator_list.layout = place(anchor::top_left, 234.0f, 78.0f);
    general.m_event_log.enabled = true;
    general.m_bomb_info.layout = place(anchor::top_left, 444.0f, 78.0f);
}

// The Configs page lists a real folder. The tool gives it a throwaway one in memory only, so the user's own folder and
// the saved choice are neither shown nor changed. The folder is created here and is removed only if it was.
class demo_config_folder
{
public:
    demo_config_folder()
    {
        std::error_code error{};
        std::filesystem::path shared{L"C:\\Users\\Public\\PASTA"};
        if (std::filesystem::exists(shared, error) || !std::filesystem::create_directories(shared / L"configs", error))
            return;
        m_root = shared;
        access::set_config_folder(m_root / L"configs");
        m_ready = true;
        for (const auto* name : {"Legit", "Practice", "Deathmatch"})
            m_ready &= config::library().save_current_as(name) == config::config_library::outcome::done;
    }
    ~demo_config_folder()
    {
        std::error_code error{};
        if (!m_root.empty())
            std::filesystem::remove_all(m_root, error);
    }
    demo_config_folder(const demo_config_folder&) = delete;
    demo_config_folder& operator=(const demo_config_folder&) = delete;
    [[nodiscard]] bool ready() const { return m_ready; }

private:
    std::filesystem::path m_root{};
    bool m_ready{};
};

// Every tab of every page, for looking over the menu after a change. These images are never part of the README.
void capture_review(studio& set)
{
    constexpr int groups[]{7, 7, 7, 1, 1, 5, 1};
    for (int page = 0; page < static_cast<int>(std::size(groups)); ++page)
        for (int group = 0; group < groups[page]; ++group)
        {
            // The weapon tabs share one layout: Global and one that inherits it are enough.
            if (page < 2 && group > 1)
                break;
            // The Configs page and the locked rows are shown in their other state than in the README images.
            auto& crosshair = config::visual_settings.m_crosshair;
            crosshair.enabled = page != 2;
            set.page(std::format("tab-{}-{}.png", page, group).c_str(), page, group);
        }
    set.page("popup-own-aim.png", 3, 0, ImVec2{60.0f, 333.0f});
    set.hover("hint-icon.png", 2, 0, ImVec2{550.0f, 25.0f});
    set.hover("hint-search.png", 0, 0, ImVec2{782.0f, 648.0f});
    config::general_settings.language = 1;
    set.page("ru-own-aim.png", 3, 0, ImVec2{60.0f, 333.0f});
    set.hover("ru-walkbot.png", 3, 0, ImVec2{60.0f, 400.0f});
    set.hover("ru-aimbot.png", 0, 0, ImVec2{60.0f, 214.0f});
    set.page("ru-misc.png", 5, 1, ImVec2{60.0f, 368.0f}); // Show Event Log
    set.overlays("ru-overlay.png");
    config::general_settings.language = 0;
    config::general_settings.m_event_log.position = 1;
    config::general_settings.m_watermark.show_profile = true;
    set.overlays("overlay-right.png");
}

[[nodiscard]] int capture_all(const std::filesystem::path& output, const bool review)
{
    std::error_code error{};
    std::filesystem::create_directories(output, error);

    // The menu is drawn at twice its size, so nothing here depends on the monitor's DPI.
    ui::g_menu_user_name_override = "Player";
    apply_demo_settings();
    access::set_spectators({{"player1", 0, 0}, {"player2", 0, 0}});

    // Never destroyed: the product's own shutdown order does not apply to a tool that is about to exit.
    auto& set = *new studio{output};
    if (!set.open())
    {
        std::puts("FAILED  could not start the renderer");
        return 1;
    }
    set.wait_for_model();
    if (review)
    {
        const demo_config_folder folder{};
        capture_review(set);
        return set.failed() ? 1 : 0;
    }
    set.page("page-aimbot.png", 0);
    set.page("page-aimbot-settings.png", 0, 0, ImVec2{60.0f, 276.0f}); // Humanizer Profile
    set.page("page-triggerbot.png", 1);
    set.page("page-visuals.png", 2);
    set.page("page-walkbot.png", 3);
    set.page("page-automation.png", 4, 0, ImVec2{60.0f, 148.0f}); // Auto Rejoin
    set.page("page-misc.png", 5, 1);
    set.page("page-grenades.png", 5, 3, ImVec2{60.0f, 148.0f}); // Lineup Helper
    bool configs{};
    {
        const demo_config_folder folder{};
        configs = folder.ready();
        if (configs)
            set.page("page-configs.png", 6);
        else
            std::puts("FAILED  page-configs.png: the demo config folder could not be prepared");
    }
    set.overlays("overlay-panels.png");
    return set.failed() || !configs ? 1 : 0;
}
} // namespace

int wmain(const int count, wchar_t** arguments)
{
    if (FAILED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 1;
    int result = 2;
    if (count == 4 && std::wstring_view{arguments[1]} == L"--bmp")
        result = convert_loader_capture(arguments[2], arguments[3]) ? 0 : 1;
    else if (count == 2)
        result = capture_all(arguments[1], false);
    else if (count == 3 && std::wstring_view{arguments[1]} == L"--review")
        result = capture_all(arguments[2], true);
    else
        std::puts("usage: pasta_screenshots <output folder>\n       pasta_screenshots --review <output folder>   every tab\n"
                  "       pasta_screenshots --bmp <capture.bmp> <out.png>");
    std::fflush(stdout);
    // Skips static teardown for the same reason the studio is not destroyed.
    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(result));
    return result;
}
