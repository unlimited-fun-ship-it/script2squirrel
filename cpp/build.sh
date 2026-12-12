#!/usr/bin/env bash
# Build totalwar-script-converter: CLI (Linux/Windows) and GUI (Linux X11/OpenGL, Windows DX11).
# The GUI is compiled from the vendored Dear ImGui sources — no external GUI libraries.
set -eu
cd "$(dirname "$0")"
CXX="${CXX:-g++}"
CC_WIN="${CC_WIN:-x86_64-w64-mingw32-g++}"
IMGUI="imgui"
IMGUI_SRC="$IMGUI/imgui.cpp $IMGUI/imgui_draw.cpp $IMGUI/imgui_tables.cpp $IMGUI/imgui_widgets.cpp"

echo "building linux CLI with $CXX"
"$CXX" -O2 -std=c++17 -static -static-libgcc -static-libstdc++ totalwar_script_converter.cpp -o totalwar-script-converter-linux-x86_64

if pkg-config --exists x11 gl 2>/dev/null; then
    echo "building linux GUI (bundled Dear ImGui + X11/OpenGL)"
    "$CXX" -O2 -std=c++17 gui_linux.cpp $IMGUI_SRC -I"$IMGUI" \
        -o totalwar-script-converter-gui-linux-x86_64 $(pkg-config --cflags --libs x11 gl) -ldl -pthread
else
    echo "note: X11/OpenGL development files not found; skipping linux GUI"
fi

if command -v "$CC_WIN" >/dev/null 2>&1; then
    echo "building windows CLI with $CC_WIN"
    "$CC_WIN" -O2 -std=c++17 -static -static-libgcc -static-libstdc++ totalwar_script_converter.cpp \
        -o totalwar-script-converter-windows-x86_64.exe -lwinhttp
    echo "building windows GUI (bundled Dear ImGui + Win32/DirectX 11)"
    "$CC_WIN" -O2 -std=c++17 -mwindows -static -static-libgcc -static-libstdc++ \
        -I"$IMGUI" -I"$IMGUI/backends" \
        gui_win32.cpp $IMGUI_SRC \
        "$IMGUI/backends/imgui_impl_win32.cpp" "$IMGUI/backends/imgui_impl_dx11.cpp" \
        -o totalwar-script-converter-gui-windows-x86_64.exe \
        -ld3d11 -ldxgi -ldwmapi -lcomdlg32 -lshell32 -lole32 -ld3dcompiler -lwinhttp
else
    echo "note: $CC_WIN not found; skipping windows binaries"
fi

# Transition aliases: the old script2squirrel names still work this release.
copy_alias() {
    if [ -f "$1" ]; then
        cp -f "$1" "$2"
        echo "alias: $2 -> $1"
    fi
}
copy_alias totalwar-script-converter-linux-x86_64 script2squirrel-linux-x86_64
copy_alias totalwar-script-converter-linux-x86_64 script2squirrel
copy_alias totalwar-script-converter-gui-linux-x86_64 script2squirrel-gui-linux-x86_64
copy_alias totalwar-script-converter-windows-x86_64.exe script2squirrel-windows-x86_64.exe
copy_alias totalwar-script-converter-windows-x86_64.exe script2squirrel.exe
copy_alias totalwar-script-converter-gui-windows-x86_64.exe script2squirrel-gui-windows-x86_64.exe
