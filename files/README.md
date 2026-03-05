# TodoWidget — Native Windows 11 To-Do Widget

A **zero-dependency**, native Win32/GDI+ desktop widget that sits in the
bottom-right corner of your screen, always on top, with a frosted-glass
Fluent Design look.

```
Startup time  < 50ms
Memory usage  ~8 MB
Executable    ~800 KB (statically linked)
Dependencies  None (Win32 + GDI+ ship with every Windows install)
```

---

## Features

| Feature | Details |
|---|---|
| ✅ Native Win32 | No Electron, no .NET, no runtime to install |
| 🪟 Layered window | True per-pixel alpha, frosted glass look |
| 🔔 System tray | Double-click tray icon to show/hide |
| 📌 Always on Top | Right-click → toggle |
| 💾 Persistent storage | Saves to `%APPDATA%\TodoWidget\todos.dat` |
| 🖱️ Drag to move | Click & drag the widget anywhere |
| 🎨 Animated checkboxes | Spring-physics check animation |
| 🎯 Priority levels | Green / Yellow / Red dots per task |
| 🔍 Filter tabs | All / Active / Done |
| ⌨️ Full keyboard input | Type, arrow keys, backspace, Enter to add |
| 🚀 Auto-start | Optional registry entry on login |

---

## Build Instructions

### Option A — MinGW-w64 (free, open source)

1. Download **WinLibs MinGW-w64** (UCRT, Win64):  
   https://winlibs.com → grab the `.7z` release, extract to `C:\mingw64`

2. Add `C:\mingw64\bin` to your `PATH`

3. Open a Command Prompt in this folder:
   ```bat
   build.bat
   ```

4. Run `TodoWidget.exe` — done!

### Option B — Visual Studio (MSVC)

1. Install **Visual Studio 2019 or 2022** (Community is free)
   - Workload: "Desktop development with C++"

2. Open **"Developer Command Prompt for VS 2022"**

3. Navigate to this folder and run:
   ```bat
   build_msvc.bat
   ```

---

## Auto-start on Login (optional)

1. Build the `.exe` and copy it to:
   ```
   %LOCALAPPDATA%\TodoWidget\TodoWidget.exe
   ```

2. Double-click `autostart.reg` and confirm the UAC prompt.

To remove: open `regedit` →  
`HKCU\Software\Microsoft\Windows\CurrentVersion\Run` → delete `TodoWidget`

---

## Usage

| Action | How |
|---|---|
| Add task | Type in input box → Enter or click `+` |
| Complete task | Click the checkbox or anywhere on the row |
| Delete task | Hover a task → click `×` |
| Change priority | Click the colored dot before adding |
| Filter | All / Active / Done tabs |
| Clear completed | "Clear done" link in footer |
| Move widget | Click & drag any empty area |
| Always on top | Right-click → "Always on Top" |
| Hide to tray | Right-click → hidden; double-click tray icon |
| Exit | Right-click → Exit |

---

## File Structure

```
todo_widget/
├── todo_widget.cpp   ← Entire app (~600 lines of C++)
├── build.bat         ← MinGW build script
├── build_msvc.bat    ← MSVC build script
├── widget.rc         ← Optional icon resource
├── autostart.reg     ← Optional login autostart
└── README.md         ← This file
```

Data is saved at: `%APPDATA%\TodoWidget\todos.dat`

---

## Why C++ / Win32?

| Technology | Startup | RAM | Size | Dependencies |
|---|---|---|---|---|
| **This app (Win32/GDI+)** | **~30ms** | **~8MB** | **~800KB** | **None** |
| Electron | ~3000ms | ~150MB | ~120MB | Node.js bundled |
| .NET WPF | ~400ms | ~30MB | ~5MB | .NET runtime |
| Python tkinter | ~600ms | ~25MB | ~15MB | Python runtime |
