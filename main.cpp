#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <stdexcept>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include <cmath>
#include <array>
#include <windowsx.h>
#include <cwchar>
#include <fstream>
#include <string>
#include <string_view>

using Microsoft::WRL::ComPtr;

static void Check(HRESULT result, const char* operation) {
    if (FAILED(result)) throw std::runtime_error(operation);
}

struct Graphics {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swapchain;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;

    void Create(HWND window = nullptr, UINT width = 500, UINT height = 420) {
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL level;
        if (window) {
            DXGI_SWAP_CHAIN_DESC desc{};
            desc.BufferCount = 2;
            desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.OutputWindow = window;
            desc.SampleDesc.Count = 1;
            desc.Windowed = TRUE;
            desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            Check(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                nullptr, 0, D3D11_SDK_VERSION, &desc, &swapchain, &device, &level, &context),
                "Create DX11 window device");
            Check(swapchain->GetBuffer(0, IID_PPV_ARGS(&texture)), "Get swapchain texture");
        } else {
            Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0,
                D3D11_SDK_VERSION, &device, &level, &context), "Create DX11 render device");
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET;
            Check(device->CreateTexture2D(&desc, nullptr, &texture), "Create render texture");
        }
        Check(device->CreateRenderTargetView(texture.Get(), nullptr, &target), "Create render target");
    }

    void Render() {
        const float clear[] = {0.055f, 0.06f, 0.07f, 1.0f};
        ID3D11RenderTargetView* view = target.Get();
        context->OMSetRenderTargets(1, &view, nullptr);
        context->ClearRenderTargetView(target.Get(), clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    void Save(const std::filesystem::path& path) {
        D3D11_TEXTURE2D_DESC desc;
        texture->GetDesc(&desc);
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(device->CreateTexture2D(&desc, nullptr, &staging), "Create readback texture");
        context->CopyResource(staging.Get(), texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read rendered texture");
        try {
            ComPtr<IWICImagingFactory> factory;
            Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory)), "Create PNG factory");
            ComPtr<IWICStream> stream;
            Check(factory->CreateStream(&stream), "Create PNG stream");
            Check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "Open PNG output");
            ComPtr<IWICBitmapEncoder> encoder;
            Check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "Create PNG encoder");
            Check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Initialize PNG encoder");
            ComPtr<IWICBitmapFrameEncode> frame;
            ComPtr<IPropertyBag2> properties;
            Check(encoder->CreateNewFrame(&frame, &properties), "Create PNG frame");
            Check(frame->Initialize(properties.Get()), "Initialize PNG frame");
            Check(frame->SetSize(desc.Width, desc.Height), "Set PNG dimensions");
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
            Check(frame->SetPixelFormat(&format), "Set PNG format");
            if (format != GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("Unsupported PNG pixel format");
            std::vector<BYTE> pixels(desc.Width * desc.Height * 4);
            for (UINT y = 0; y < desc.Height; ++y) {
                const BYTE* source = static_cast<const BYTE*>(mapped.pData) + y * mapped.RowPitch;
                BYTE* destination = pixels.data() + y * desc.Width * 4;
                for (UINT x = 0; x < desc.Width; ++x) {
                    destination[x * 4] = source[x * 4 + 2];
                    destination[x * 4 + 1] = source[x * 4 + 1];
                    destination[x * 4 + 2] = source[x * 4];
                    destination[x * 4 + 3] = source[x * 4 + 3];
                }
            }
            Check(frame->WritePixels(desc.Height, desc.Width * 4,
                static_cast<UINT>(pixels.size()), pixels.data()), "Write PNG pixels");
            Check(frame->Commit(), "Commit PNG frame");
            Check(encoder->Commit(), "Commit PNG");
        } catch (...) {
            context->Unmap(staging.Get(), 0);
            throw;
        }
        context->Unmap(staging.Get(), 0);
    }
};

namespace clean_login {

struct CloseMotion {
    float glow = 0.f;
    float backlight = 0.f;
};

inline bool CloseControl(const char* id, ImVec2 origin, ImVec2 size, CloseMotion& motion,
                         ImVec4 idle = ImVec4(150.f / 255, 150.f / 255, 158.f / 255, 1.f),
                         ImVec4 lit = ImVec4(1.f, 1.f, 1.f, 1.f)) {
    ImGui::SetCursorScreenPos(origin);
    const bool clicked = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const bool focused = io.NavVisible && ImGui::IsItemFocused();
    const float ease = 1.f - std::exp(-io.DeltaTime / 0.045f);
    const float target = hovered || held || focused ? 1.f : 0.f;
    const float backlight = held ? 40.f : hovered ? 18.f : 0.f;
    motion.glow += (target - motion.glow) * ease;
    motion.backlight += (backlight - motion.backlight) * ease;
    const ImU32 color = ImGui::GetColorU32(ImVec4(
        idle.x + (lit.x - idle.x) * motion.glow, idle.y + (lit.y - idle.y) * motion.glow,
        idle.z + (lit.z - idle.z) * motion.glow, 1.f));
    const float x = origin.x + size.x / 2.f;
    const float y = origin.y + size.y / 2.f;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const int alpha = static_cast<int>(motion.backlight + .5f);
    if (alpha > 0) draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
        IM_COL32(255, 255, 255, alpha), 5.f);
    const float scale = (size.x < size.y ? size.x : size.y) / 26.f;
    const float arm = 4.5f * scale;
    draw->AddLine(ImVec2(x - arm, y - arm), ImVec2(x + arm, y + arm), color, 1.5f * scale);
    draw->AddLine(ImVec2(x + arm, y - arm), ImVec2(x - arm, y + arm), color, 1.5f * scale);
    return clicked;
}

} // namespace clean_login

namespace clean_login {

enum class LoginIcon { User, Lock };

inline constexpr ImU32 kLoginIconMono = IM_COL32(147, 147, 149, 255);
inline constexpr ImU32 kLoginIconRed = IM_COL32(164, 29, 38, 255);

inline void DrawLoginIcon(ImDrawList& draw, LoginIcon icon, ImVec2 center, float size,
                          ImU32 ink, ImU32 field_color) {
    const float scale = size / 16.f;
    const auto at = [&](float x, float y) {
        return ImVec2(center.x + (x - 8.f) * scale, center.y + (y - 8.f) * scale);
    };

    if (icon == LoginIcon::User) {
        draw.AddCircleFilled(at(8.f, 4.f), 2.85f * scale, ink, 24);
        draw.PathLineTo(at(2.4f, 14.6f));
        draw.PathBezierCubicCurveTo(at(2.4f, 11.f), at(4.6f, 8.6f), at(8.f, 8.6f));
        draw.PathBezierCubicCurveTo(at(11.4f, 8.6f), at(13.6f, 11.f), at(13.6f, 14.6f));
        draw.PathLineTo(at(13.6f, 15.f));
        draw.PathLineTo(at(2.4f, 15.f));
        draw.PathFillConvex(ink);
        return;
    }

    constexpr float pi = 3.14159265f;
    draw.PathLineTo(at(4.65f, 8.f));
    draw.PathArcTo(at(8.f, 5.2f), 3.35f * scale, pi, 2.f * pi, 24);
    draw.PathLineTo(at(11.35f, 8.f));
    draw.PathStroke(ink, 1.45f * scale);
    draw.AddRectFilled(at(2.3f, 6.7f), at(13.7f, 15.f), ink, 1.75f * scale);
    draw.AddCircleFilled(at(8.f, 10.1f), 1.03f * scale, field_color, 16);
    draw.AddRectFilled(at(7.5f, 10.1f), at(8.5f, 12.4f), field_color, .35f * scale);
}

} // namespace clean_login

namespace clean_login::layout {

// Author coordinates use the 347 × 312 crop. Display at the larger reference size.
inline constexpr int ReferenceWidth = 347, ReferenceHeight = 312;
inline constexpr int Width = 500, Height = 420;
inline constexpr float UiScale = static_cast<float>(Width) / ReferenceWidth;
inline constexpr float S(float value) { return value * UiScale; }
inline constexpr float FormLeft = S(96.f), FormWidth = S(155.f);
inline constexpr float FieldHeight = S(26.f);
inline constexpr float UsernameTop = S(157.f), PasswordTop = S(193.f), ButtonTop = S(234.f);
inline constexpr float CloseX = S(332.f), CloseY = S(15.f), CloseSize = S(24.f);
inline constexpr double PreviewSeconds = 4.0;
inline constexpr int PanelShade = 10, FieldShade = 7, FieldHintShade = 204;

inline void DrawFormStatus(ImDrawList& draw, ImFont& font, const char* message) {
    const float top = ButtonTop + FieldHeight + S(5.f);
    const float height = S(18.f);
    const float font_size = S(8.8f);
    const float text_width = font.CalcTextSizeA(font_size, FormWidth, 0.f, message).x;
    const ImVec4 clip(FormLeft, top, FormLeft + FormWidth, top + height);
    const ImVec2 position((Width - text_width) / 2.f, top + (height - font_size) / 2.f);
    draw.AddText(&font, font_size, position, IM_COL32(244, 244, 244, 255), message,
        nullptr, 0.f, &clip);
}

inline void DrawParticles(ImDrawList& draw, double time) {
    constexpr ImVec2 anchors[] = {
        {344, 4}, {146, 22}, {151, 22}, {176, 21}, {63, 28}, {81, 31}, {103, 43},
        {335, 49}, {211, 59}, {255, 54}, {330, 81}, {239, 104}, {222, 130}, {208, 144},
        {177, 147}, {277, 120}, {288, 124}, {302, 142}, {9, 141}, {43, 179},
        {88, 217}, {291, 218}, {67, 224}, {346, 234}, {21, 244}, {90, 254},
        {88, 264}, {116, 254}, {215, 196}, {189, 254}, {182, 267}, {307, 298},
        {167, 309}, {183, 142}, {150, 99}
    };
    constexpr int links[][2] = {
        {0, 7}, {7, 10}, {1, 2}, {2, 3}, {1, 6}, {2, 8}, {2, 34}, {4, 5}, {5, 6},
        {8, 9}, {8, 11}, {9, 11}, {11, 12}, {12, 13}, {12, 33}, {13, 14}, {13, 33},
        {11, 15}, {15, 16}, {15, 17}, {16, 17}, {18, 19}, {19, 22}, {20, 22},
        {20, 25}, {20, 26}, {20, 27}, {22, 24}, {22, 25}, {22, 26}, {25, 26},
        {25, 27}, {26, 27}, {29, 30}, {30, 32}
    };

    const auto reflect = [](double position, float limit) {
        const double span = limit - 4.0;
        double p = std::fmod(position - 2.0, span * 2.0);
        if (p < 0.0) p += span * 2.0;
        return static_cast<float>(2.0 + (p <= span ? p : span * 2.0 - p));
    };
    std::array<ImVec2, IM_ARRAYSIZE(anchors)> points{};
    for (size_t i = 0; i < points.size(); ++i) {
        const double angle = .7 + static_cast<double>(i) * 2.39;
        const double speed = 15.0 + static_cast<double>((i * 13) % 17);
        points[i] = {reflect(anchors[i].x + std::cos(angle) * speed * time, ReferenceWidth),
                     reflect(anchors[i].y + std::sin(angle) * speed * time, ReferenceHeight)};
    }

    const auto to_screen = [](ImVec2 position) {
        return ImVec2(S(position.x), position.y * static_cast<float>(Height) / ReferenceHeight);
    };
    for (size_t i = 0; i < IM_ARRAYSIZE(links); ++i) {
        const auto& edge = links[i];
        const auto a = points[edge[0]], b = points[edge[1]];
        const float distance = std::hypot(a.x - b.x, a.y - b.y);
        const float falloff = distance < 45.f ? 1.f : (76.f - distance) / 31.f;
        const int alpha = static_cast<int>((i % 4 == 0 ? 65 : 43) * falloff);
        if (alpha > 0) draw.AddLine(to_screen(a), to_screen(b), IM_COL32(151, 151, 151, alpha), S(.85f));
    }
    // Let nearby points establish new dim links as the original groups drift apart.
    const float appear = static_cast<float>(time < 1.0 ? time : 1.0);
    for (size_t i = 0; i < points.size(); ++i) {
        for (size_t j = i + 1; j < points.size(); ++j) {
            const auto a = points[i], b = points[j];
            const float distance = std::hypot(a.x - b.x, a.y - b.y);
            if (distance < 37.f) {
                const int alpha = static_cast<int>((37.f - distance) * 1.1f * appear);
                if (alpha > 0) draw.AddLine(to_screen(a), to_screen(b), IM_COL32(151, 151, 151, alpha), S(.85f));
            }
        }
    }
    for (size_t i = 0; i < points.size(); ++i) {
        const int shade = i % 3 == 0 ? 181 : 153;
        draw.AddCircleFilled(to_screen(points[i]), S(i % 3 == 0 ? 1.55f : 1.42f),
            IM_COL32(shade, shade, shade, 255), 12);
    }
}

} // namespace clean_login::layout

namespace reference_login {

using namespace clean_login::layout;

inline void DrawMonogram(ImDrawList& draw, float y_offset = 0.f, float scale = 1.f) {
    constexpr ImVec2 stem[] = {
        {167.3f,83.2f}, {161.7f,92.9f}, {156.8f,95.7f}, {133.2f,95.7f}, {136.f,90.8f},
        {156.2f,91.5f}, {158.9f,88.7f}, {167.3f,64.5f}, {177.f,62.4f}
    };
    constexpr ImVec2 sweep[] = {
        {200.6f,54.8f}, {185.3f,72.1f}, {172.8f,76.3f}, {173.5f,74.9f},
        {192.9f,57.5f}, {191.5f,56.2f}, {151.3f,65.9f}, {157.5f,57.5f},
        {200.6f,49.9f}, {202.f,51.3f}
    };
    constexpr ImVec2 leg[] = {
        {172.8f,77.7f}, {177.f,76.3f}, {184.6f,74.9f}, {204.f,92.9f}, {202.f,92.9f}
    };
    const ImU32 white = IM_COL32(244, 244, 244, 255);
    const auto fill = [&](const auto& polygon) {
        for (const ImVec2 position : polygon) {
            draw.PathLineTo(ImVec2(
                S(ReferenceWidth / 2.f + (position.x - ReferenceWidth / 2.f) * scale),
                S(72.f + (position.y - 72.f) * scale + y_offset)));
        }
        draw.PathFillConcave(white);
    };
    fill(stem);
    fill(sweep);
    fill(leg);
}

} // namespace reference_login

namespace clean_login {

// Keep the Win32 message pump and renderer running while moving a borderless window.
class WindowDrag {
public:
    static constexpr LONG DefaultGripHeight = 90;

    static bool IsGrip(POINT point, LONG width, LONG height, LONG caption_controls,
                       const RECT* interactive_area = nullptr) {
        return point.x >= 0 && point.x < width - caption_controls &&
            point.y >= 0 && point.y < height && (!interactive_area || !PtInRect(interactive_area, point));
    }

    static POINT Position(POINT origin, POINT anchor, POINT cursor) {
        return {origin.x + cursor.x - anchor.x, origin.y + cursor.y - anchor.y};
    }

    bool Handle(HWND window, UINT message, WPARAM buttons, LPARAM position,
                LONG grip_height, LONG caption_controls, const RECT* interactive_area = nullptr) {
        switch (message) {
        case WM_LBUTTONDOWN: {
            RECT client{};
            if (!GetClientRect(window, &client) ||
                !IsGrip({GET_X_LPARAM(position), GET_Y_LPARAM(position)},
                    client.right, grip_height, caption_controls, interactive_area)) return false;
            RECT bounds{};
            if (!GetWindowRect(window, &bounds) || !GetCursorPos(&anchor_)) return false;
            origin_ = {bounds.left, bounds.top};
            SetCapture(window);
            active_ = GetCapture() == window;
            return active_;
        }
        case WM_MOUSEMOVE: {
            if (!active_) return false;
            if (!(buttons & MK_LBUTTON)) {
                Stop(window);
                return true;
            }
            POINT cursor{};
            if (GetCursorPos(&cursor)) {
                const POINT next = Position(origin_, anchor_, cursor);
                SetWindowPos(window, nullptr, next.x, next.y, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            }
            return true;
        }
        case WM_LBUTTONUP:
            if (!active_) return false;
            Stop(window);
            return true;
        case WM_CANCELMODE:
            Stop(window);
            return false;
        case WM_CAPTURECHANGED:
            active_ = false;
            return false;
        default:
            return false;
        }
    }

private:
    void Stop(HWND window) {
        if (!active_) return;
        active_ = false;
        if (GetCapture() == window) ReleaseCapture();
    }

    POINT anchor_{};
    POINT origin_{};
    bool active_ = false;
};

} // namespace clean_login

namespace {

constexpr UINT kWidth = reference_login::Width;
constexpr UINT kHeight = reference_login::Height;
constexpr float kFormWidth = reference_login::FormWidth;
constexpr float kFormLeft = reference_login::FormLeft;
constexpr float kFieldHeight = reference_login::FieldHeight;
constexpr float kUsernameTop = reference_login::UsernameTop;
constexpr float kPasswordTop = reference_login::PasswordTop;
constexpr float kButtonTop = reference_login::ButtonTop;
using reference_login::S;
constexpr LONG kDragGrip = static_cast<LONG>(S(clean_login::WindowDrag::DefaultGripHeight));
constexpr LONG kCaptionReserve = static_cast<LONG>(S(48.f));
constexpr int kPanelShade = reference_login::PanelShade;
constexpr int kControlShade = reference_login::FieldShade;
constexpr auto kDemoUser = std::string_view("demo");
constexpr auto kDemoPassword = std::string_view("cleanui-demo");

ImFont* body_font = nullptr;

enum class Result { Empty, MissingFields, Invalid, SignedIn };

struct Login {
    std::array<char, 97> username{};
    std::array<char, 129> password{};
    Result result = Result::Empty;
    bool demo_ready = false;
    bool close_requested = false;
    clean_login::CloseMotion close_motion;
    ImU32 field_icon_color = clean_login::kLoginIconMono;

    void Submit() {
        const std::string_view user(username.data());
        const std::string_view secret(password.data());
        if (user.empty() || secret.empty()) {
            result = Result::MissingFields;
            return;
        }
        result = user == kDemoUser && secret == kDemoPassword ? Result::SignedIn : Result::Invalid;
        SecureZeroMemory(password.data(), password.size());
    }

    ~Login() { SecureZeroMemory(password.data(), password.size()); }
};

ImVec4 Gray(int value) {
    const float color = value / 255.f;
    return ImVec4(color, color, color, 1.f);
}

ImU32 Ink(int value) { return IM_COL32(value, value, value, 255); }

ImFont* ReadFont(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (!input || length <= 0 || length > 16 * 1024 * 1024) return ImGui::GetIO().Fonts->AddFontDefault();
    const auto bytes = static_cast<int>(length);
    void* data = IM_ALLOC(bytes);
    input.seekg(0);
    if (!input.read(static_cast<char*>(data), bytes)) {
        IM_FREE(data);
        return ImGui::GetIO().Fonts->AddFontDefault();
    }
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, bytes, 15.f);
}

void SetTheme() {
    auto& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(0, 0);
    style.WindowBorderSize = 0.f;
    style.FramePadding = ImVec2(0, 0);
    style.FrameRounding = kFieldHeight / 2.f;
    style.Colors[ImGuiCol_WindowBg] = Gray(kPanelShade);
    style.Colors[ImGuiCol_Text] = Gray(233);
    style.Colors[ImGuiCol_TextDisabled] = Gray(137);
    style.Colors[ImGuiCol_InputTextCursor] = Gray(231);
    style.Colors[ImGuiCol_TextSelectedBg] = Gray(58);
    style.Colors[ImGuiCol_NavCursor] = Gray(115);
    style.Colors[ImGuiCol_Button] = Gray(kControlShade);
    style.Colors[ImGuiCol_ButtonHovered] = Gray(21);
    style.Colors[ImGuiCol_ButtonActive] = Gray(30);
    style.Colors[ImGuiCol_Border] = Gray(26);
}

void Text(float x, float y, const char* text, float size, int shade = 233, ImFont* font = nullptr) {
    ImGui::GetWindowDrawList()->AddText(font ? font : body_font, size, ImVec2(x, y), Ink(shade), text);
}

void Center(float y, const char* text, float size, int shade, ImFont* font) {
    const float text_width = font->CalcTextSizeA(S(size), static_cast<float>(kWidth), 0.f, text).x;
    Text((kWidth - text_width) / 2.f, S(y), text, S(size), shade, font);
}

struct FieldEvent {
    bool enter;
    bool edited;
};

FieldEvent Field(const char* label, const char* id, char* buffer, size_t capacity, float y,
                 bool password, ImU32 icon_color) {
    const ImVec2 a(kFormLeft, y);
    const ImVec2 b(kFormLeft + kFormWidth, y + kFieldHeight);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(a, b, Ink(kControlShade), kFieldHeight / 2.f);

    ImGui::SetCursorScreenPos(ImVec2(a.x, y));
    ImGui::SetNextItemWidth(kFormWidth - S(27.f));
    ImGui::PushFont(body_font, S(10.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(15.f), (kFieldHeight - ImGui::GetFontSize()) / 2.f));
    const ImVec4 transparent(0, 0, 0, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, transparent);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, transparent);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, transparent);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, Gray(reference_login::FieldHintShade));
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue;
    if (password) flags |= ImGuiInputTextFlags_Password;
    const bool enter = ImGui::InputTextWithHint(id, label, buffer, capacity, flags);
    const bool edited = ImGui::IsItemEdited();
    const bool focused = ImGui::IsItemActive() || ImGui::IsItemFocused();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    ImGui::PopFont();

    draw->AddRect(a, b, Ink(focused && ImGui::GetIO().NavVisible ? 49 : 4), kFieldHeight / 2.f, S(1.f));
    const auto icon = password ? clean_login::LoginIcon::Lock : clean_login::LoginIcon::User;
    clean_login::DrawLoginIcon(*draw, icon, ImVec2(b.x - S(18.f), y + kFieldHeight / 2.f + S(password ? 0.f : 2.f)),
        S(password ? 9.f : 11.f), icon_color, Ink(kControlShade));
    return {enter, edited};
}

bool Action(const char* label, ImVec2 origin = ImVec2(kFormLeft, kButtonTop),
            ImVec2 size = ImVec2(kFormWidth, kFieldHeight), float rounding = kFieldHeight / 2.f,
            float font_size = 10.5f) {
    ImGui::SetCursorScreenPos(origin);
    ImGui::PushFont(body_font, S(font_size));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, S(1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, rounding);
    ImGui::PushStyleColor(ImGuiCol_Border, Gray(4));
    const bool clicked = ImGui::Button(label, size);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    return clicked;
}

void Draw(Login& state, double animation_time) {
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(kWidth, kHeight), ImGuiCond_Always);
    ImGui::PushFont(body_font, S(15.f));
    ImGui::Begin("##login", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
    reference_login::DrawParticles(*ImGui::GetWindowDrawList(),
        animation_time < 0.0 ? ImGui::GetTime() : animation_time);

    if (state.result == Result::SignedIn) {
        reference_login::DrawMonogram(*ImGui::GetWindowDrawList(), 53.f, .9f);
        if (Action(state.demo_ready ? "Ready" : "Continue", ImVec2(S(104.f), S(190.f)),
                ImVec2(S(139.f), S(35.f)), S(4.f), 11.f)) state.demo_ready = true;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            state.result = Result::Empty;
            state.demo_ready = false;
            state.username.fill('\0');
        }
    } else {
        reference_login::DrawMonogram(*ImGui::GetWindowDrawList());
        Center(130, "Login", 11.5f, 208, body_font);
        const auto username = Field("Username", "##username", state.username.data(), state.username.size(),
            kUsernameTop, false, state.field_icon_color);
        if (username.enter && state.password[0] == '\0') ImGui::SetKeyboardFocusHere();
        const auto password = Field("Password", "##password", state.password.data(), state.password.size(),
            kPasswordTop, true, state.field_icon_color);
        if (username.edited || password.edited) state.result = Result::Empty;
        const bool clicked = Action("Login");
        if (clicked || password.enter || (username.enter && state.password[0] != '\0')) state.Submit();
        if (state.result == Result::MissingFields)
            reference_login::DrawFormStatus(*ImGui::GetWindowDrawList(), *body_font, "Enter username and password");
        if (state.result == Result::Invalid)
            reference_login::DrawFormStatus(*ImGui::GetWindowDrawList(), *body_font, "Check your login details");
    }

    const float close = reference_login::CloseSize;
    if (clean_login::CloseControl("##close", ImVec2(reference_login::CloseX - close / 2, reference_login::CloseY - close / 2),
            ImVec2(close, close), state.close_motion))
        state.close_requested = true;
    ImGui::End();
    ImGui::PopFont();
}

std::filesystem::path FontDirectory() {
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) throw std::runtime_error("Locate app fonts");
    path.resize(length);
    return std::filesystem::path(path).parent_path() / "fonts";
}

struct Ui {
    explicit Ui(Graphics& graphics, HWND window = nullptr) : window_(window) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.DisplaySize = ImVec2(kWidth, kHeight);
        io.DeltaTime = 1.f / 60.f;
        const auto fonts = FontDirectory();
        body_font = ReadFont(fonts / "Inter-Regular.ttf");
        io.FontDefault = body_font;
        SetTheme();
        if (!ImGui_ImplDX11_Init(graphics.device.Get(), graphics.context.Get())) {
            ImGui::DestroyContext();
            throw std::runtime_error("Initialize DirectX UI");
        }
        if (window_ && !ImGui_ImplWin32_Init(window_)) {
            ImGui_ImplDX11_Shutdown();
            ImGui::DestroyContext();
            throw std::runtime_error("Initialize Windows UI");
        }
    }

    ~Ui() {
        if (window_) ImGui_ImplWin32_Shutdown();
        ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext();
    }

    void Frame(Graphics& graphics, Login& state, double animation_time = -1.0) const {
        ImGui_ImplDX11_NewFrame();
        if (window_) ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        Draw(state, animation_time);
        ImGui::Render();
        graphics.Render();
    }

private:
    HWND window_;
};

enum class Preview { Default, CloseHover, InvalidPassword, RedIcons, Reference, Launcher };

void RenderPreview(const std::filesystem::path& path, Preview preview) {
    Graphics graphics;
    graphics.Create(nullptr, kWidth, kHeight);
    Ui ui(graphics);
    Login state;
    const bool hover_close = preview == Preview::CloseHover;
    if (hover_close) ImGui::GetIO().AddMousePosEvent(reference_login::CloseX, reference_login::CloseY);
    if (preview == Preview::InvalidPassword) state.result = Result::Invalid;
    if (preview == Preview::RedIcons) state.field_icon_color = clean_login::kLoginIconRed;
    if (preview == Preview::Reference) strcpy_s(state.username.data(), state.username.size(), "Renaissance");
    if (preview == Preview::Launcher) state.result = Result::SignedIn;
    for (int i = 0; i < (hover_close ? 50 : 4); ++i) ui.Frame(graphics, state, 0.0);
    if (hover_close && state.close_motion.glow < .95f) throw std::runtime_error("Close hover did not fade in");
    graphics.Save(path);
}

void RenderAnimation(const std::filesystem::path& directory) {
    constexpr int frames = 120;
    std::filesystem::create_directories(directory);
    Graphics graphics;
    graphics.Create(nullptr, kWidth, kHeight);
    Ui ui(graphics);
    Login state;
    for (int i = 0; i < 4; ++i) ui.Frame(graphics, state, 0.0);
    for (int i = 0; i < frames; ++i) {
        ui.Frame(graphics, state, reference_login::PreviewSeconds * i / frames);
        wchar_t filename[24];
        std::swprintf(filename, IM_ARRAYSIZE(filename), L"login-%03d.png", i);
        graphics.Save(directory / filename);
    }
}

void CheckFlow() {
    Graphics graphics;
    graphics.Create(nullptr, kWidth, kHeight);
    Ui ui(graphics);
    ImGuiIO& io = ImGui::GetIO();
    Login state;
    const auto frame = [&] { ui.Frame(graphics, state); };
    const auto click = [&](float x, float y) {
        io.AddMousePosEvent(x, y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
    };
    for (int i = 0; i < 4; ++i) frame();
    click(kWidth / 2.f, kButtonTop + kFieldHeight / 2);
    if (state.result != Result::MissingFields) throw std::runtime_error("Empty sign-in was not handled");

    click(kFormLeft + 26, kUsernameTop + kFieldHeight / 2);
    io.AddInputCharactersUTF8(kDemoUser.data());
    frame();
    click(kFormLeft + 26, kPasswordTop + kFieldHeight / 2);
    io.AddInputCharactersUTF8("incorrect");
    frame();
    click(kWidth / 2.f, kButtonTop + kFieldHeight / 2);
    if (state.result != Result::Invalid || state.password[0] != '\0') {
        throw std::runtime_error("Invalid password was not rejected and cleared");
    }

    click(kFormLeft + 26, kPasswordTop + kFieldHeight / 2);
    io.AddInputCharactersUTF8(kDemoPassword.data());
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frame();
    if (state.result != Result::SignedIn || state.password[0] != '\0') {
        throw std::runtime_error("Demo sign-in failed");
    }
    click(kWidth / 2.f, S(207.f));
    if (!state.demo_ready) throw std::runtime_error("Launcher did not confirm the demo action");
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    if (state.result != Result::Empty) throw std::runtime_error("Sign-out failed");

    io.AddMousePosEvent(reference_login::CloseX, reference_login::CloseY);
    const float unlit = state.close_motion.glow;
    frame();
    if (!(state.close_motion.glow > unlit && state.close_motion.glow < 1.f))
        throw std::runtime_error("Close hover should fade in over multiple frames");
    for (int i = 0; i < 30; ++i) frame();
    if (state.close_motion.glow < .95f || state.close_motion.backlight < 17.f)
        throw std::runtime_error("Close hover did not reach its target");
    io.AddMouseButtonEvent(0, true);
    frame();
    if (state.close_motion.backlight <= 18.f) throw std::runtime_error("Close press did not lighten the control");
    io.AddMousePosEvent(210, 80);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    if (state.close_requested) throw std::runtime_error("Release outside should not close the window");
    if (!(state.close_motion.glow > 0.f && state.close_motion.glow < .99f))
        throw std::runtime_error("Close hover should fade out over multiple frames");
    click(reference_login::CloseX, reference_login::CloseY);
    if (!state.close_requested) throw std::runtime_error("Close click was not handled");

    if (!clean_login::WindowDrag::IsGrip({120, 80}, kWidth, kDragGrip, kCaptionReserve) ||
        clean_login::WindowDrag::IsGrip({static_cast<LONG>(reference_login::CloseX),
            static_cast<LONG>(reference_login::CloseY)}, kWidth, kDragGrip, kCaptionReserve) ||
        clean_login::WindowDrag::IsGrip({static_cast<LONG>(kFormLeft + 20),
            static_cast<LONG>(kUsernameTop + 10)}, kWidth, kDragGrip, kCaptionReserve)) {
        throw std::runtime_error("Drag grip must exclude the close control and form");
    }
    const POINT moved = clean_login::WindowDrag::Position({-400, 200}, {-280, 220}, {43, -30});
    if (moved.x != -77 || moved.y != -50) throw std::runtime_error("Drag lost the cursor offset");
}

} // namespace

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    static clean_login::WindowDrag drag;
    if (drag.Handle(hwnd, msg, wp, lp, kDragGrip, kCaptionReserve)) return 0;
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return TRUE;
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RunWindow() {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW klass{};
    klass.cbSize = sizeof(klass);
    klass.style = CS_CLASSDC;
    klass.lpfnWndProc = WindowProc;
    klass.hInstance = instance;
    klass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    klass.lpszClassName = L"CleanLoginWindow";
    if (!RegisterClassExW(&klass)) throw std::runtime_error("Register login window");
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = work.left + (work.right - work.left - static_cast<int>(kWidth)) / 2;
    const int y = work.top + (work.bottom - work.top - static_cast<int>(kHeight)) / 2;
    HWND window = CreateWindowExW(WS_EX_APPWINDOW, klass.lpszClassName, L"Sign in", WS_POPUP | WS_SYSMENU,
        x, y, kWidth, kHeight, nullptr, nullptr, instance, nullptr);
    if (!window) throw std::runtime_error("Create login window");

    Graphics graphics;
    graphics.Create(window, kWidth, kHeight);
    {
        Ui ui(graphics, window);
        Login state;
        ShowWindow(window, SW_SHOW);
        bool running = true;
        while (running && !state.close_requested) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) running = false;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (!running) break;
            if (IsIconic(window)) {
                WaitMessage();
                continue;
            }
            ui.Frame(graphics, state);
            const HRESULT presented = graphics.swapchain->Present(1, 0);
            Check(presented, "Present login window");
            if (presented == DXGI_STATUS_OCCLUDED) Sleep(20);
        }
    }
    if (IsWindow(window)) DestroyWindow(window);
    UnregisterClassW(klass.lpszClassName, instance);
}

int wmain(int argc, wchar_t** argv) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com)) return 1;
    int status = 0;
    try {
        if (argc == 1) RunWindow();
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render") RenderPreview(argv[2], Preview::Default);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render-hover") RenderPreview(argv[2], Preview::CloseHover);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render-error") RenderPreview(argv[2], Preview::InvalidPassword);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render-red-icons") RenderPreview(argv[2], Preview::RedIcons);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render-reference") RenderPreview(argv[2], Preview::Reference);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render-launcher") RenderPreview(argv[2], Preview::Launcher);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--render-animation") RenderAnimation(argv[2]);
        else if (argc == 2 && std::wstring_view(argv[1]) == L"--self-test") CheckFlow();
        else status = 2;
    } catch (const std::exception& error) {
        if (argc == 1) MessageBoxA(nullptr, error.what(), "Clean Login", MB_ICONERROR);
        else {
            const std::string message = std::string(error.what()) + "\n";
            DWORD written = 0;
            WriteFile(GetStdHandle(STD_ERROR_HANDLE), message.data(), static_cast<DWORD>(message.size()), &written, nullptr);
        }
        status = 1;
    }
    CoUninitialize();
    return status;
}
