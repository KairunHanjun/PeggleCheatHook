# Peggle Deluxe v1.01 Internal Trainer

An internal x86 (`Win32`) C++ trainer DLL (`PeggleHook.dll`) and standalone remote-thread injector (`PeggleTrainer.exe`) for **Peggle Deluxe v1.01** (`popcapgame1.exe`), built with [MinHook](https://github.com/TsudaKageyu/minhook).

The trainer hooks directly into the game's main logic loop and peg-collision handler to modify board state, repaint peg sprites in real time, and render status notifications using the game's native floating-text engine.

## Features & Hotkeys

| Key | Action | Description |
| :--- | :--- | :--- |
| **`F1`** | Master Toggle | Enables or disables custom powerup overrides on peg impact. |
| **`F2`** | All Green Pegs | Converts all unhit non-orange pegs on the board to **Green** (Powerup) and refreshes their sprites. |
| **`F3`** | All Purple Pegs | Converts all unhit non-orange pegs on the board to **Purple** (Point Boost) and refreshes their sprites. |
| **`F4`** | Single Orange Peg | Converts all unhit orange pegs except one to Blue and sets the remaining orange counter to `1`. |
| **`F5`** | Cycle Powerup Mode | Cycles through 12 powerup presets and displays the active selection via an in-game floating banner and window title update. |
| **`F6`** | Add Shots | Adds `+10` balls directly to the active player's Ball-O-Tron. |
| **`END`** | Unload Trainer | Safely removes all MinHook detours, closes the console window, and ejects `PeggleHook.dll` without closing the game. |

### `F5` Powerup Presets
* **Character Default** (normal gameplay behavior)
* **Chaos Combo** (simultaneous Multiball + SpookyBall + Fireball)
* **Individual Master Powers:** Multiball, Fireball, SpookyBall, SpaceBlast, ZenShot, SuperGuide, Flippers, Pyramid, FlowerPower, TimeBomb

## Technical Overview

* **Main-Thread Synchronization:** Hooks the primary gameplay tick (`popcapgame1.exe + 0x66F10`) to execute board mutations and `std::list<Peg*>` traversals (`LogicMgr + 0x344`) safely on the game's main thread.
* **Collision & Powerup Detour:** Hooks `LogicMgr::PegHit` (`0x6F480`) using `__fastcall` to emulate MSVC `__thiscall` (`ECX = this`), invoking `LogicMgr::ActivatePowerup` (`0x6EDF0`) and managing per-ball state flags (`Ball + 0x160` / `0x161`).
* **Native HUD Feedback:** Populates PopCap's 28-byte inline `SexyString` SSO buffer (`0x0CEA0`) and calls `LogicMgr::AddFloatingText` (`0x69EB0`) to render live hotkey feedback beneath the cannon.
* **Standalone Injector:** `PeggleTrainer.exe` locates `popcapgame1.exe` via `CreateToolhelp32Snapshot` and injects `PeggleHook.dll` using `VirtualAllocEx` + `CreateRemoteThread` (`LoadLibraryA`).

## Building from Source

### Prerequisites
* Windows (x86/x64)
* Visual Studio (v110 / 2012 or newer with `Win32` toolset)
* [MinHook](https://github.com/TsudaKageyu/minhook) (`MinHook.h` and 32-bit `libMinHook` or source files)

### Build Steps
1. Open the solution in Visual Studio and set the configuration to **`Release | Win32`**.
2. In **PeggleHook → Properties → C/C++ → General**, add your MinHook `include` directory to **Additional Include Directories**.
3. Under **C/C++ → Code Generation**, set **Runtime Library** to **Multi-threaded (`/MT`)** for both `PeggleHook` and `PeggleTrainer` so the binaries run standalone without external MSVC runtime DLLs.
4. Build the solution (`Ctrl+Shift+B`). Both `PeggleHook.dll` and `PeggleTrainer.exe` will output to `Release\`.

## Usage

1. Place `PeggleTrainer.exe` and `PeggleHook.dll` in the same folder.
2. Launch **Peggle Deluxe v1.01** (`popcapgame1.exe`).
3. Run `PeggleTrainer.exe`—it will automatically attach to the game and open the trainer console window.
4. Enter any stage and use **`F1`–`F6`** to modify the board, or press **`END`** to cleanly unload the mod.

## Compatibility & Disclaimer

* **Target Version:** Built specifically for **Peggle Deluxe v1.01** (`popcapgame1.exe`, 32-bit). Using this on other versions (such as *Peggle Nights* or *Peggle Extreme*) will fail due to differing function offsets.
* **Disclaimer:** Created strictly for single-player experimentation and educational reverse-engineering study.
