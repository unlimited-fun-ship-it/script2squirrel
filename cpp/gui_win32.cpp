// totalwar-script-converter GUI — native Windows GUI (Dear ImGui + Win32 + DirectX 11).
// Self-contained executable: the GUI library is vendored and compiled in; only OS DLLs at runtime.
//
// Build (cross-compile from Linux):
//   x86_64-w64-mingw32-g++ -O2 -std=c++23 -mwindows -static \
//       gui_win32.cpp imgui/imgui.cpp ... -Iimgui -Iimgui/backends \
//       -ld3d11 -ldxgi -ldwmapi -lcomdlg32 -lshell32 -lole32 -o totalwar-script-converter-gui-windows-x86_64.exe
// See cpp/build.sh.
//
// Assembled by an AI agent (DeepSeek); no human review. Dear ImGui is MIT-licensed (cpp/imgui/LICENSE.txt).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <commdlg.h>
#include <shellapi.h>
#include <tchar.h>

#include <string>
#include <vector>

#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#include "totalwar_script_converter_core.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ---------------------------------------------------------------------------
// D3D11 plumbing
// ---------------------------------------------------------------------------

static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
static bool g_done = false;

static void CreateRenderTarget() {
    ID3D11Texture2D* back_buffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&back_buffer));
    if (back_buffer) {
        g_pd3dDevice->CreateRenderTargetView(back_buffer, nullptr, &g_mainRenderTargetView);
        back_buffer->Release();
    }
}

static void CleanupRenderTarget() {
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

static bool CreateDeviceD3D(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL feature_level{};
    const HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain,
        &g_pd3dDevice, &feature_level, &g_pd3dDeviceContext);
    if (res != S_OK) {
        return false;
    }
    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) {
        g_pSwapChain->Release();
        g_pSwapChain = nullptr;
    }
    if (g_pd3dDeviceContext) {
        g_pd3dDeviceContext->Release();
        g_pd3dDeviceContext = nullptr;
    }
    if (g_pd3dDevice) {
        g_pd3dDevice->Release();
        g_pd3dDevice = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Win32 window
// ---------------------------------------------------------------------------

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui::GetCurrentContext() != nullptr && ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) {
        return true;
    }
    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, static_cast<UINT>(LOWORD(lParam)),
                                        static_cast<UINT>(HIWORD(lParam)), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) {
            return 0;
        }
        break;
    case WM_DROPFILES: {
        char path[MAX_PATH]{};
        if (DragQueryFileA(reinterpret_cast<HDROP>(wParam), 0, path, MAX_PATH) != 0) {
            // Handled by the application state below through the pending message.
            PostMessageA(hWnd, WM_APP + 1, 0, reinterpret_cast<LPARAM>(_strdup(path)));
        }
        DragFinish(reinterpret_cast<HDROP>(wParam));
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcA(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Application state / conversion
// ---------------------------------------------------------------------------

struct AppState {
    std::string input_path;
    std::string output_path;
    bool source_lines = false;
    bool strict = false;
    bool optimize = false;
    bool aggressive = false;
    bool suggest_factor = false;
    bool factor_helpers = false;
    std::string factoring_text;
    std::string status;
    bool status_error = false;
    bool has_report = false;
    Report report;
    std::string report_json;
    bool auto_convert_pending = false;
};

static std::string replace_extension(const std::string& path, const char* new_ext) {
    const size_t slash = path.find_last_of("\\/");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return path + new_ext;
    }
    return path.substr(0, dot) + new_ext;
}

static void set_input(AppState& app, const std::string& path) {
    app.input_path = path;
    app.output_path = replace_extension(path, ".nut");
}

static void do_convert(AppState& app) {
    if (app.input_path.empty()) {
        app.status = "Choose a campaign_script.txt first.";
        app.status_error = true;
        return;
    }
    if (app.output_path.empty()) {
        app.output_path = replace_extension(app.input_path, ".nut");
    }
    app.status = "Converting...";
    app.status_error = false;
    try {
        app.report = convert(fs::path(app.input_path), fs::path(app.output_path), std::nullopt, app.source_lines,
                             app.optimize, app.aggressive, app.factor_helpers);
        app.report_json = report_to_json(app.report);
        app.has_report = true;
        app.factoring_text.clear();
        if (app.suggest_factor) {
            try {
                app.factoring_text = format_factoring(suggest_factoring_file(fs::path(app.input_path)));
            }
            catch (const std::exception& exc) {
                app.factoring_text = std::string("factoring analysis failed: ") + exc.what();
            }
        }
        char buffer[512];
        std::snprintf(buffer, sizeof(buffer),
                      "Converted %d source lines -> %d Squirrel lines. monitors: %d, conditions: %d, commands: %d, unmapped: %d%s",
                      app.report.source_lines, app.report.output_lines, app.report.monitors,
                      app.report.conditions, app.report.commands,
                      static_cast<int>(app.report.unsupported.size()),
                      (app.strict && !app.report.unsupported.empty()) ? " (strict: unmapped items!)" : "");
        app.status = buffer;
        app.status_error = app.strict && !app.report.unsupported.empty();
    }
    catch (const std::exception& exc) {
        app.status = std::string("Error: ") + exc.what();
        app.status_error = true;
        app.has_report = false;
    }
}

static bool open_file_dialog(std::string& out_path, bool save, const char* title, const char* filter,
                             const char* default_ext) {
    char buffer[MAX_PATH]{};
    if (!out_path.empty() && out_path.size() < sizeof(buffer)) {
        std::memcpy(buffer, out_path.c_str(), out_path.size());
    }
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buffer;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : 0);
    if (save && default_ext) {
        ofn.lpstrDefExt = default_ext;
    }
    const BOOL ok = save ? GetSaveFileNameA(&ofn) : GetOpenFileNameA(&ofn);
    if (!ok) {
        return false;
    }
    out_path = buffer;
    return true;
}

// ---------------------------------------------------------------------------
// UI frame
// ---------------------------------------------------------------------------

static char g_input_buffer[1024] = {};
static char g_output_buffer[1024] = {};
static size_t g_report_scroll = 0;

static void copy_to_buffer(const std::string& value, char* buffer) {
    std::snprintf(buffer, 1024, "%s", value.c_str());
}

static void draw_ui(AppState& app) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("totalwar-script-converter", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    ImGui::TextUnformatted("totalwar-script-converter - campaign text script to Squirrel");
    ImGui::TextDisabled("Windows GUI. Drag a campaign_script.txt onto the window, or use Browse.");
    ImGui::Separator();

    if (ImGui::Button("Browse input...")) {
        std::string picked;
        if (open_file_dialog(picked, false, "Choose campaign script",
                             "Campaign script (*.txt)\0*.txt\0All files\0*.*\0", nullptr)) {
            set_input(app, picked);
        }
    }
    ImGui::SameLine();
    copy_to_buffer(app.input_path, g_input_buffer);
    if (ImGui::InputText("##input", g_input_buffer, sizeof(g_input_buffer))) {
        app.input_path = g_input_buffer;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("campaign script");

    if (ImGui::Button("Browse output...")) {
        std::string picked = app.output_path;
        if (open_file_dialog(picked, true, "Choose output Squirrel module",
                             "Squirrel module (*.nut)\0*.nut\0All files\0*.*\0", "nut")) {
            app.output_path = picked;
        }
    }
    ImGui::SameLine();
    copy_to_buffer(app.output_path, g_output_buffer);
    if (ImGui::InputText("##output", g_output_buffer, sizeof(g_output_buffer))) {
        app.output_path = g_output_buffer;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("output .nut");

    ImGui::Separator();
    ImGui::Checkbox("Emit // file:line source comments", &app.source_lines);
    ImGui::SameLine(0, 24);
    ImGui::Checkbox("Strict (flag unmapped items)", &app.strict);
    ImGui::SameLine(0, 24);
    ImGui::Checkbox("Optimize output", &app.optimize);
    ImGui::SameLine(0, 24);
    ImGui::Checkbox("Aggressive", &app.aggressive);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Drop unused counters and merge monitors with identical event/conditions");
    }
    ImGui::Checkbox("Suggest monitor factories", &app.suggest_factor);
    ImGui::SameLine(0, 24);
    ImGui::Checkbox("Emit monitor factories", &app.factor_helpers);

    if (ImGui::Button("Convert", ImVec2(160, 0))) {
        do_convert(app);
    }
    ImGui::SameLine();
    const bool can_report = app.has_report;
    ImGui::BeginDisabled(!can_report);
    if (ImGui::Button("Save report...")) {
        std::string report_path = replace_extension(app.output_path, ".report.json");
        if (open_file_dialog(report_path, true, "Save conversion report", "JSON (*.json)\0*.json\0All files\0*.*\0", "json")) {
            std::ofstream out(report_path, std::ios::binary);
            if (out) {
                out.write(app.report_json.data(), static_cast<std::streamsize>(app.report_json.size()));
                app.status = "Report saved: " + report_path;
                app.status_error = false;
            }
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Check for updates")) {
        app.status = format_update_check(check_for_updates());
        app.status_error = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Open output folder")) {
        const std::string dir = fs::path(app.output_path).parent_path().string();
        if (!dir.empty()) {
            ShellExecuteA(nullptr, "open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

    ImGui::Separator();
    ImGui::TextColored(app.status_error ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f) : ImVec4(0.60f, 0.85f, 0.60f, 1.0f),
                       "%s", app.status.c_str());

    if (app.has_report) {
        ImGui::Separator();
        ImGui::Text("Monitors: %d   Conditions: %d   Commands: %d   Unmapped: %d",
                    app.report.monitors, app.report.conditions, app.report.commands,
                    static_cast<int>(app.report.unsupported.size()));
        if (app.optimize) {
            ImGui::Text("Optimized: dead statements %d, empty monitors %d, constant ifs %d, trailing returns %d",
                        app.report.optimizations.dead_statements, app.report.optimizations.empty_monitors,
                        app.report.optimizations.constant_ifs, app.report.optimizations.trailing_returns);
            if (app.aggressive) {
                ImGui::Text("Aggressive: unused counters %d, merged monitors %d",
                            app.report.optimizations.unused_counters, app.report.optimizations.merged_monitors);
            }
        }
        if (app.factor_helpers) {
            ImGui::Text("Factored: %d helper(s), %d monitor(s) replaced",
                        app.report.factory_helpers, app.report.factory_monitors);
        }
        if (!app.report.included.empty()) {
            std::string included;
            for (size_t i = 0; i < app.report.included.size(); ++i) {
                if (i) included += ", ";
                included += app.report.included[i];
            }
            ImGui::Text("Included: %s", included.c_str());
        }
        if (!app.report.unsupported.empty() || !app.factoring_text.empty()) {
            ImGui::BeginChild("report", ImVec2(0, 0), ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_HorizontalScrollbar);
            if (!app.report.unsupported.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "Unmapped items:");
                for (const ReportItem& item : app.report.unsupported) {
                    ImGui::Text("line %d: %s: %s", item.line, item.reason.c_str(), item.text.c_str());
                }
            }
            if (!app.factoring_text.empty()) {
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1.0f), "Monitor factory candidates:");
                ImGui::TextUnformatted(app.factoring_text.c_str());
            }
            ImGui::EndChild();
        }
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR lpCmdLine, int) {
    // Command line: gui.exe [input] [output] [--auto]
    std::vector<std::string> args;
    {
        int argc = 0;
        LPWSTR* argv_w = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv_w) {
            for (int i = 1; i < argc; ++i) {
                char narrow[MAX_PATH * 2]{};
                WideCharToMultiByte(CP_UTF8, 0, argv_w[i], -1, narrow, sizeof(narrow), nullptr, nullptr);
                args.emplace_back(narrow);
            }
            LocalFree(argv_w);
        }
    }
    AppState app;
    bool auto_convert = false;
    std::vector<std::string> positional;
    for (const std::string& arg : args) {
        if (arg == "--auto") {
            auto_convert = true;
        }
        else {
            positional.push_back(arg);
        }
    }
    if (!positional.empty()) {
        set_input(app, positional[0]);
    }
    if (positional.size() > 1) {
        app.output_path = positional[1];
    }
    app.auto_convert_pending = auto_convert;

    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "totalwar_script_converter_gui";
    RegisterClassExA(&wc);

    HWND hwnd = CreateWindowA(wc.lpszClassName, "totalwar-script-converter", WS_OVERLAPPEDWINDOW, 100, 100, 1000, 780,
                              nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
        MessageBoxA(nullptr, "Failed to create the window.", "totalwar-script-converter", MB_ICONERROR);
        return 1;
    }
    DragAcceptFiles(hwnd, TRUE);
    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        DestroyWindow(hwnd);
        UnregisterClassA(wc.lpszClassName, wc.hInstance);
        MessageBoxA(nullptr, "Failed to initialise Direct3D 11.", "totalwar-script-converter", MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    bool first_frame = true;
    MSG msg{};
    while (!g_done) {
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) {
                g_done = true;
            }
            if (msg.message == WM_APP + 1) {
                const char* path = reinterpret_cast<const char*>(msg.lParam);
                if (path) {
                    set_input(app, path);
                    std::free(const_cast<char*>(path));
                }
            }
        }
        if (g_done) {
            break;
        }
        if (app.auto_convert_pending && first_frame) {
            do_convert(app);
            app.auto_convert_pending = false;
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        draw_ui(app);
        ImGui::Render();
        const float clear_color[4] = {0.08f, 0.09f, 0.11f, 1.0f};
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0);
        first_frame = false;
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    return 0;
}
