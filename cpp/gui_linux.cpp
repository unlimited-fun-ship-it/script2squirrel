// totalwar-script-converter GUI — native Linux GUI (Dear ImGui + X11 + OpenGL/GLX).
// The GUI library is vendored and compiled into the executable; at runtime it uses only the
// X11/OpenGL libraries that every desktop Linux (Linux Mint etc.) already ships.
//
// Build: see cpp/build.sh (compiles this file with the bundled imgui sources and links
// -lX11 -lGL).
// See cpp/build.sh.
//
// Assembled by an AI agent (DeepSeek); no human review. Dear ImGui is MIT-licensed (imgui/LICENSE.txt).

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <GL/gl.h>
#include <GL/glx.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "totalwar_script_converter_core.hpp"

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// X11 / GLX state
// ---------------------------------------------------------------------------

static Display* g_display = nullptr;
static Window g_window = 0;
static Colormap g_colormap = 0;
static GLXContext g_gl_context = nullptr;
static Atom g_wm_delete = 0;
static bool g_done = false;
static int g_width = 1000;
static int g_height = 780;

static void open_browser_link(const std::string& path) {
    const std::string command = "xdg-open \"" + path + "\" >/dev/null 2>&1 &";
    const int rc = std::system(command.c_str());
    (void)rc;
}

static std::string replace_extension(const std::string& path, const char* new_ext) {
    const size_t slash = path.find_last_of('/');
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return path + new_ext;
    }
    return path.substr(0, dot) + new_ext;
}

// ---------------------------------------------------------------------------
// ImGui renderer (legacy OpenGL 2.1 fixed function; no loader dependency)
// ---------------------------------------------------------------------------

static GLuint g_font_texture = 0;

static bool init_gl() {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_SCISSOR_TEST);

    ImGuiIO& io = ImGui::GetIO();
    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    glGenTextures(1, &g_font_texture);
    glBindTexture(GL_TEXTURE_2D, g_font_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    io.Fonts->SetTexID(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(&g_font_texture)));
    return true;
}

static void render_draw_data(ImDrawData* draw_data) {
    glViewport(0, 0, g_width, g_height);
    glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, draw_data->DisplaySize.x, draw_data->DisplaySize.y, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnable(GL_TEXTURE_2D);

    for (int n = 0; n < draw_data->CmdListsCount; ++n) {
        const ImDrawList* cmd_list = draw_data->CmdLists[n];
        const ImDrawVert* vtx_buffer = cmd_list->VtxBuffer.Data;
        const ImDrawIdx* idx_buffer = cmd_list->IdxBuffer.Data;

        glVertexPointer(2, GL_FLOAT, sizeof(ImDrawVert), &vtx_buffer->pos);
        glTexCoordPointer(2, GL_FLOAT, sizeof(ImDrawVert), &vtx_buffer->uv);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(ImDrawVert), &vtx_buffer->col);

        for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; ++cmd_i) {
            const ImDrawCmd* pcmd = &cmd_list->CmdBuffer[cmd_i];
            if (pcmd->UserCallback) {
                pcmd->UserCallback(cmd_list, pcmd);
                continue;
            }
            if (pcmd->ElemCount == 0) {
                continue;
            }
            const ImVec4& clip = pcmd->ClipRect;
            glScissor(static_cast<GLint>(clip.x), static_cast<GLint>(g_height - clip.w),
                      static_cast<GLsizei>(clip.z - clip.x), static_cast<GLsizei>(clip.w - clip.y));
            const ImTextureID texture_id = pcmd->GetTexID();
            glBindTexture(GL_TEXTURE_2D, *reinterpret_cast<const GLuint*>(static_cast<intptr_t>(texture_id)));
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pcmd->ElemCount), GL_UNSIGNED_SHORT,
                           idx_buffer + pcmd->IdxOffset);
        }
    }

    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);

    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
}

// ---------------------------------------------------------------------------
// Input mapping
// ---------------------------------------------------------------------------

static ImGuiKey key_from_keysym(KeySym sym) {
    switch (sym) {
    case XK_Tab: return ImGuiKey_Tab;
    case XK_Left: return ImGuiKey_LeftArrow;
    case XK_Right: return ImGuiKey_RightArrow;
    case XK_Up: return ImGuiKey_UpArrow;
    case XK_Down: return ImGuiKey_DownArrow;
    case XK_Page_Up: return ImGuiKey_PageUp;
    case XK_Page_Down: return ImGuiKey_PageDown;
    case XK_Home: return ImGuiKey_Home;
    case XK_End: return ImGuiKey_End;
    case XK_Insert: return ImGuiKey_Insert;
    case XK_Delete: return ImGuiKey_Delete;
    case XK_BackSpace: return ImGuiKey_Backspace;
    case XK_space: return ImGuiKey_Space;
    case XK_Return: return ImGuiKey_Enter;
    case XK_KP_Enter: return ImGuiKey_KeypadEnter;
    case XK_Escape: return ImGuiKey_Escape;
    case XK_Control_L: case XK_Control_R: return ImGuiKey_LeftCtrl;
    case XK_Shift_L: case XK_Shift_R: return ImGuiKey_LeftShift;
    case XK_Alt_L: case XK_Alt_R: return ImGuiKey_LeftAlt;
    case XK_Super_L: case XK_Super_R: return ImGuiKey_LeftSuper;
    case XK_Caps_Lock: return ImGuiKey_CapsLock;
    case XK_A: case XK_a: return ImGuiKey_A;
    case XK_B: case XK_b: return ImGuiKey_B;
    case XK_C: case XK_c: return ImGuiKey_C;
    case XK_D: case XK_d: return ImGuiKey_D;
    case XK_E: case XK_e: return ImGuiKey_E;
    case XK_F: case XK_f: return ImGuiKey_F;
    case XK_G: case XK_g: return ImGuiKey_G;
    case XK_H: case XK_h: return ImGuiKey_H;
    case XK_I: case XK_i: return ImGuiKey_I;
    case XK_J: case XK_j: return ImGuiKey_J;
    case XK_K: case XK_k: return ImGuiKey_K;
    case XK_L: case XK_l: return ImGuiKey_L;
    case XK_M: case XK_m: return ImGuiKey_M;
    case XK_N: case XK_n: return ImGuiKey_N;
    case XK_O: case XK_o: return ImGuiKey_O;
    case XK_P: case XK_p: return ImGuiKey_P;
    case XK_Q: case XK_q: return ImGuiKey_Q;
    case XK_R: case XK_r: return ImGuiKey_R;
    case XK_S: case XK_s: return ImGuiKey_S;
    case XK_T: case XK_t: return ImGuiKey_T;
    case XK_U: case XK_u: return ImGuiKey_U;
    case XK_V: case XK_v: return ImGuiKey_V;
    case XK_W: case XK_w: return ImGuiKey_W;
    case XK_X: case XK_x: return ImGuiKey_X;
    case XK_Y: case XK_y: return ImGuiKey_Y;
    case XK_Z: case XK_z: return ImGuiKey_Z;
    case XK_F1: return ImGuiKey_F1;
    case XK_F2: return ImGuiKey_F2;
    case XK_F3: return ImGuiKey_F3;
    case XK_F4: return ImGuiKey_F4;
    case XK_F5: return ImGuiKey_F5;
    case XK_F6: return ImGuiKey_F6;
    case XK_F7: return ImGuiKey_F7;
    case XK_F8: return ImGuiKey_F8;
    case XK_F9: return ImGuiKey_F9;
    case XK_F10: return ImGuiKey_F10;
    case XK_F11: return ImGuiKey_F11;
    case XK_F12: return ImGuiKey_F12;
    default: return ImGuiKey_None;
    }
}

static void handle_event(XEvent& event) {
    ImGuiIO& io = ImGui::GetIO();
    switch (event.type) {
    case Expose:
        break;
    case ConfigureNotify:
        g_width = event.xconfigure.width;
        g_height = event.xconfigure.height;
        break;
    case ClientMessage:
        if (static_cast<Atom>(event.xclient.data.l[0]) == g_wm_delete) {
            g_done = true;
        }
        break;
    case MotionNotify:
        io.AddMousePosEvent(static_cast<float>(event.xmotion.x), static_cast<float>(event.xmotion.y));
        break;
    case ButtonPress:
    case ButtonRelease: {
        const bool down = event.type == ButtonPress;
        if (event.xbutton.button == Button1) io.AddMouseButtonEvent(0, down);
        else if (event.xbutton.button == Button2) io.AddMouseButtonEvent(1, down);
        else if (event.xbutton.button == Button3) io.AddMouseButtonEvent(2, down);
        else if (event.xbutton.button == Button4 && down) io.AddMouseWheelEvent(0.0f, 1.0f);
        else if (event.xbutton.button == Button5 && down) io.AddMouseWheelEvent(0.0f, -1.0f);
        break;
    }
    case KeyPress:
    case KeyRelease: {
        KeySym sym = XLookupKeysym(&event.xkey, 0);
        const bool down = event.type == KeyPress;
        const ImGuiKey key = key_from_keysym(sym);
        if (key != ImGuiKey_None) {
            io.AddKeyEvent(key, down);
        }
        if (down) {
            char text[32]{};
            KeySym ignored = 0;
            const int len = XLookupString(&event.xkey, text, sizeof(text) - 1, &ignored, nullptr);
            if (len > 0) {
                text[len] = '\0';
                io.AddInputCharactersUTF8(text);
            }
        }
        break;
    }
    case FocusIn:
        io.AddFocusEvent(true);
        break;
    case FocusOut:
        io.AddFocusEvent(false);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// In-app file chooser (no GTK/Qt dependency)
// ---------------------------------------------------------------------------

struct FileChooser {
    bool open_requested = false;
    bool show = false;
    bool save_mode = false;
    bool accepted = false;
    std::string directory;
    char filename[512] = {};
    std::string* target = nullptr;
    std::string error;
};

static void chooser_open(FileChooser& chooser, std::string* target, bool save, const std::string& current) {
    chooser.show = true;
    chooser.open_requested = false;
    chooser.save_mode = save;
    chooser.target = target;
    chooser.error.clear();
    chooser.accepted = false;
    fs::path path(current);
    chooser.directory = path.parent_path().empty() ? fs::current_path().string() : path.parent_path().string();
    std::snprintf(chooser.filename, sizeof(chooser.filename), "%s", save ? path.filename().string().c_str() : "");
}

static void draw_file_chooser(FileChooser& chooser) {
    if (chooser.open_requested) {
        chooser.open_requested = false;
        ImGui::OpenPopup(chooser.save_mode ? "Choose output file##chooser" : "Choose file##chooser");
    }
    const char* title = chooser.save_mode ? "Choose output file##chooser" : "Choose file##chooser";
    ImGui::SetNextWindowSize(ImVec2(720, 460), ImGuiCond_FirstUseEver);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    char dir_buffer[1024];
    std::snprintf(dir_buffer, sizeof(dir_buffer), "%s", chooser.directory.c_str());
    ImGui::SetNextItemWidth(-120);
    if (ImGui::InputText("##dir", dir_buffer, sizeof(dir_buffer))) {
        chooser.directory = dir_buffer;
    }
    ImGui::SameLine();
    if (ImGui::Button("Up")) {
        fs::path parent = fs::path(chooser.directory).parent_path();
        if (!parent.empty()) chooser.directory = parent.string();
    }
    ImGui::SameLine();
    if (ImGui::Button("Home")) {
        const char* home = std::getenv("HOME");
        if (home) chooser.directory = home;
    }

    std::vector<fs::directory_entry> entries;
    std::error_code ec;
    for (fs::directory_iterator it(chooser.directory, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        entries.push_back(*it);
    }
    std::sort(entries.begin(), entries.end(), [](const fs::directory_entry& a, const fs::directory_entry& b) {
        const bool ad = a.is_directory();
        const bool bd = b.is_directory();
        if (ad != bd) return ad;
        return lower_ascii(a.path().filename().string()) < lower_ascii(b.path().filename().string());
    });

    ImGui::BeginChild("entries", ImVec2(0, -64), ImGuiChildFlags_Borders);
    for (const fs::directory_entry& entry : entries) {
        const std::string name = entry.path().filename().string();
        const bool is_dir = entry.is_directory();
        const std::string label = (is_dir ? "[dir] " : "      ") + name;
        if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick)) {
            if (is_dir) {
                if (ImGui::IsMouseDoubleClicked(0)) chooser.directory = entry.path().string();
            }
            else {
                std::snprintf(chooser.filename, sizeof(chooser.filename), "%s", name.c_str());
                if (ImGui::IsMouseDoubleClicked(0)) {
                    *chooser.target = entry.path().string();
                    chooser.accepted = true;
                    ImGui::CloseCurrentPopup();
                    chooser.show = false;
                    ImGui::EndChild();
                    ImGui::EndPopup();
                    return;
                }
            }
        }
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-180);
    ImGui::InputText("##filename", chooser.filename, sizeof(chooser.filename));
    ImGui::SameLine();
    if (ImGui::Button("OK", ImVec2(80, 0))) {
        const std::string name = chooser.filename;
        if (!name.empty()) {
            fs::path full = fs::path(chooser.directory) / name;
            if (chooser.save_mode && full.extension().empty()) {
                full += ".nut";
            }
            *chooser.target = full.string();
            chooser.accepted = true;
            ImGui::CloseCurrentPopup();
            chooser.show = false;
        }
        else {
            chooser.error = "Enter a filename.";
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(80, 0))) {
        ImGui::CloseCurrentPopup();
        chooser.show = false;
    }
    if (!chooser.error.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.5f, 1.0f), "%s", chooser.error.c_str());
    }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Application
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
    std::string status = "Choose a campaign_script.txt (or drag one onto the window).";
    bool status_error = false;
    bool has_report = false;
    Report report;
    std::string report_json;
    bool auto_convert_pending = false;
    bool report_save_pending = false;
    std::string report_save_path;
    FileChooser chooser;
};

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

static char g_input_buffer[1024] = {};
static char g_output_buffer[1024] = {};

static void draw_ui(AppState& app) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("totalwar-script-converter", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    ImGui::TextUnformatted("totalwar-script-converter - campaign text script to Squirrel");
    ImGui::TextDisabled("Linux GUI (X11 + OpenGL). Pick a campaign_script.txt; include_script files resolve normally.");
    ImGui::Separator();

    if (ImGui::Button("Browse input...")) {
        chooser_open(app.chooser, &app.input_path, false, app.input_path);
        app.chooser.open_requested = true;
    }
    ImGui::SameLine();
    std::snprintf(g_input_buffer, sizeof(g_input_buffer), "%s", app.input_path.c_str());
    if (ImGui::InputText("##input", g_input_buffer, sizeof(g_input_buffer))) {
        app.input_path = g_input_buffer;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("campaign script");

    if (ImGui::Button("Browse output...")) {
        chooser_open(app.chooser, &app.output_path, true, app.output_path);
        app.chooser.open_requested = true;
    }
    ImGui::SameLine();
    std::snprintf(g_output_buffer, sizeof(g_output_buffer), "%s", app.output_path.c_str());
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
    ImGui::BeginDisabled(!app.has_report);
    if (ImGui::Button("Save report...")) {
        app.report_save_path = replace_extension(app.output_path, ".report.json");
        chooser_open(app.chooser, &app.report_save_path, true, app.report_save_path);
        app.chooser.open_requested = true;
        app.report_save_pending = true;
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
        if (!dir.empty()) open_browser_link(dir);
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
            ImGui::BeginChild("report", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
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

int main(int argc, char** argv) {
    AppState app;
    bool auto_convert = false;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--auto") auto_convert = true;
        else positional.push_back(arg);
    }
    if (!positional.empty()) set_input(app, positional[0]);
    if (positional.size() > 1) app.output_path = positional[1];
    app.auto_convert_pending = auto_convert;

    g_display = XOpenDisplay(nullptr);
    if (!g_display) {
        std::fprintf(stderr, "totalwar-script-converter-gui: cannot open X display\n");
        return 1;
    }
    const int screen = DefaultScreen(g_display);
    const int fb_attribs[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8,
                              GLX_BLUE_SIZE, 8, GLX_ALPHA_SIZE, 8, GLX_DEPTH_SIZE, 24, None};
    XVisualInfo* visual = glXChooseVisual(g_display, screen, const_cast<int*>(fb_attribs));
    if (!visual) {
        std::fprintf(stderr, "totalwar-script-converter-gui: no suitable GLX visual\n");
        return 1;
    }
    g_colormap = XCreateColormap(g_display, RootWindow(g_display, visual->screen), visual->visual, AllocNone);
    XSetWindowAttributes attrs{};
    attrs.colormap = g_colormap;
    attrs.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                       PointerMotionMask | StructureNotifyMask | FocusChangeMask;
    g_window = XCreateWindow(g_display, RootWindow(g_display, visual->screen), 80, 60, g_width, g_height, 0,
                             visual->depth, InputOutput, visual->visual,
                             CWColormap | CWEventMask, &attrs);
    XStoreName(g_display, g_window, "totalwar-script-converter");
    g_wm_delete = XInternAtom(g_display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g_display, g_window, &g_wm_delete, 1);
    XMapWindow(g_display, g_window);

    g_gl_context = glXCreateContext(g_display, visual, nullptr, GL_TRUE);
    if (!g_gl_context) {
        g_gl_context = glXCreateContext(g_display, visual, nullptr, GL_FALSE);
    }
    if (!g_gl_context) {
        std::fprintf(stderr, "totalwar-script-converter-gui: cannot create OpenGL context\n");
        return 1;
    }
    glXMakeCurrent(g_display, g_window, g_gl_context);
    XFree(visual);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.BackendPlatformName = "totalwar_script_converter_x11";
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    ImGui::StyleColorsDark();
    ImGui::GetStyle().FrameRounding = 4.0f;
    init_gl();

    bool first_frame = true;
    auto last_time = std::chrono::steady_clock::now();
    while (!g_done) {
        while (XPending(g_display) > 0) {
            XEvent event;
            XNextEvent(g_display, &event);
            handle_event(event);
        }
        if (g_done) break;
        if (app.auto_convert_pending && first_frame) {
            do_convert(app);
            app.auto_convert_pending = false;
        }

        const auto now = std::chrono::steady_clock::now();
        const float dt = std::chrono::duration<float>(now - last_time).count();
        last_time = now;
        io.DisplaySize = ImVec2(static_cast<float>(g_width), static_cast<float>(g_height));
        io.DeltaTime = dt > 0.0f ? dt : 1.0f / 60.0f;
        ImGui::NewFrame();
        draw_ui(app);
        draw_file_chooser(app.chooser);
        if (app.report_save_pending && app.chooser.accepted && app.chooser.target == &app.report_save_path) {
            std::ofstream out(app.report_save_path, std::ios::binary);
            if (out) {
                out.write(app.report_json.data(), static_cast<std::streamsize>(app.report_json.size()));
                app.status = "Report saved: " + app.report_save_path;
                app.status_error = false;
            }
            else {
                app.status = "Could not write report: " + app.report_save_path;
                app.status_error = true;
            }
            app.report_save_pending = false;
        }
        if (app.report_save_pending && !app.chooser.show && !app.chooser.accepted) {
            app.report_save_pending = false;
        }
        ImGui::Render();
        render_draw_data(ImGui::GetDrawData());
        glXSwapBuffers(g_display, g_window);
        first_frame = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }

    glXMakeCurrent(g_display, None, nullptr);
    glXDestroyContext(g_display, g_gl_context);
    XDestroyWindow(g_display, g_window);
    XFreeColormap(g_display, g_colormap);
    XCloseDisplay(g_display);
    ImGui::DestroyContext();
    return 0;
}
