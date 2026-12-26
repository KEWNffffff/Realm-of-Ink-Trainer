# Realm of Ink Trainer / 墨境修改器

Standalone Lock HP trainer for **Realm of Ink** (`Realm of Ink.exe` / `GameAssembly.dll`, x64) — offline single-player use only.  
**《墨境》（Realm of Ink）** 独立锁血修改器（适配 `Realm of Ink.exe` / `GameAssembly.dll` x64）—— 仅限单人离线游玩使用。

[English](#english) | [简体中文](#简体中文)

---

## English

### Overview

**Realm of Ink Lock HP Trainer** is a lightweight, standalone Windows (x64) trainer for *Realm of Ink* (`Realm of Ink.exe` / `GameAssembly.dll`). It selectively locks the player's HP so your health never drops while keeping enemy damage, kills, and story progression completely unaffected.

### Features

- **Player Lock HP / Infinite Health**: Selectively prevents only the player's HP from decreasing; enemy damage, kills, and story triggers remain completely normal.
- **Bilingual UI (English / Chinese) with Auto-Save**: Click the **`中/EN`** button in the top-right corner to switch between English and Simplified Chinese. Your preference is saved automatically (`HKCU\Software\RealmOfInk_LockHP_Trainer`) and restored the next time you open the trainer.
- **Global Hotkeys (Fullscreen Friendly)**: Press **`Num 1`** by default to toggle Lock HP during fullscreen gameplay. Click the hotkey pill to cycle through `Num 1`, `F1`, `Num 2`, and `F2` (with automatic low-level key polling fallback if a hotkey is occupied by another app).
- **Always-on-Top & Audio Cues**: Built-in **`On Top`** window pinning and **`Sound`** cue toggles.
- **Safe IL2CPP AOB Verification & Auto-Restore**: Waits for `GameAssembly.dll` to load, scans its `il2cpp` section using a unique AOB signature before patching, and refuses writes on mismatch to protect the game process. Turning the switch off or closing the trainer automatically restores the original instructions without touching any files on disk.
- **Zero-Dependency Standalone Executable**: Statically linked native Win32 C++ binary — no runtime installers, DLLs, or extra files required. Download the single `.exe` from Releases and run it from any folder.

### How to Use

1. **Download**: Download `Realm of Ink Lock HP Trainer.exe` from the [Releases](https://github.com/KEWNffffff/Realm-of-Ink-Trainer/releases) page. No installation is needed, and it does **not** need to be placed inside the game directory.
2. **Launch the Game**: Start **Realm of Ink** (`Realm of Ink.exe`).
3. **Run the Trainer**: Double-click `Realm of Ink Lock HP Trainer.exe` (you can start it before or after launching the game — it automatically polls for `Realm of Ink.exe` and `GameAssembly.dll`).
   - *Tip*: If the status banner reports access denied, right-click the `.exe` and select **Run as Administrator**.
4. **Confirm Connection**: Wait until the status banner turns green and displays `Attached to Realm of Ink.exe (PID: ...) · Ready`.
5. **Toggle Lock HP**:
   - Press **`Num 1`** in-game (or click the **ON / OFF** switch on the trainer) to enable or disable Player Lock HP.
   - Click the hotkey pill (`Num 1`) to switch between `Num 1`, `F1`, `Num 2`, and `F2`.
6. **Header Controls**:
   - **`中/EN`**: Toggle UI language between English and Chinese (remembered across restarts).
   - **`On Top`**: Pin the trainer window above other windows.
   - **`Sound`**: Enable or mute activation/error audio cues.
7. **Restore Original Code**: Toggle the switch **OFF** or simply close the trainer — original game code in memory is restored automatically.

### Build from Source

Requires Windows 10/11 (x64) with MinGW-w64 (`g++` with C++17 support and `windres`) on `PATH`:

```powershell
# Build standalone executable: ..\Realm of Ink Lock HP Trainer.exe
.\build.ps1

# Build standalone executable + unit/integration test binaries in build/
.\build.ps1 -BuildTests
.\build\test_core.exe
```

### Disclaimer

> **For offline single-player use ONLY.**  
> Does not modify any game files on disk; all memory patches are automatically restored on toggle off or exit.

---

## 简体中文

### 简介

**墨境 (Realm of Ink) 锁血修改器** 是一款专为《墨境》（`Realm of Ink.exe` / `GameAssembly.dll` x64）打造的轻量级独立桌面修改器，可在单人离线游玩时精准锁定玩家生命值不减，同时不影响敌人受击、击杀与剧情正常推进。

### 功能特性

- **玩家锁血 / 生命值不减**：仅锁定玩家自身生命值不降低，不影响敌人受击击杀、宠物逻辑与剧情触发。
- **中英文双语切换与自动记忆**：点击右上角 **`中/EN`** 按钮即可一键切换简体中文/英文界面；切换后会自动保存设置（写入用户注册表 `HKCU\Software\RealmOfInk_LockHP_Trainer`），下次打开自动保留上次使用的语言。
- **全局热键（支持全屏游戏）**：默认快捷键为 **`Num 1`**，全屏游戏内可直接触发；点击热键胶囊可在 `Num 1`、`F1`、`Num 2`、`F2` 之间循环切换（若快捷键被其他软件占用，会自动切换到底层按键轮询）。
- **窗口置顶与音效提示**：支持一键切换 **`置顶`** 与 **`音效`** 开关。
- **安全 IL2CPP AOB 特征码校验与自动还原**：自动等待 `GameAssembly.dll` 加载完成并对 `il2cpp` 代码段执行唯一特征码匹配，未唯一匹配时自动禁止修改以保护游戏进程；不修改任何游戏磁盘文件，关闭功能开关或退出修改器时自动还原游戏原始代码。
- **单文件绿色独立运行**：采用静态链接编译的原生 Win32 C++ 程序，无需安装任何运行库或附带 DLL，从 Releases 下载单个 `.exe` 即可放在任意目录直接运行。

### 使用步骤

1. **下载程序**：前往本仓库的 [Releases](https://github.com/KEWNffffff/Realm-of-Ink-Trainer/releases) 页面下载 `Realm of Ink Lock HP Trainer.exe`（绿色单文件，无需安装，也不必放入游戏目录）。
2. **启动游戏**：运行 **《墨境》（Realm of Ink）**（`Realm of Ink.exe`）。
3. **运行修改器**：双击运行 `Realm of Ink Lock HP Trainer.exe`（先开游戏或先开修改器均可，程序会自动检测 `Realm of Ink.exe` 与 `GameAssembly.dll`）。
   - *提示*：如果界面提示“无法打开游戏进程”，请右键该 `.exe` 选择 **以管理员身份运行**。
4. **确认连接状态**：等待状态栏变为绿色并显示 `已连接 Realm of Ink.exe (PID: ...) · 就绪`。
5. **开启 / 关闭锁血**：
   - 在游戏中按下 **`Num 1`**（或点击修改器上的 **开 / 关** 开关）即可开启或关闭玩家锁血。
   - 点击界面中的热键胶囊（默认 `Num 1`）可循环切换为 `Num 1` / `F1` / `Num 2` / `F2`。
6. **顶部快捷按钮**：
   - **`中/EN`**：切换中英文界面（自动保存，下次打开生效）。
   - **`置顶`**：将修改器窗口保持在最前端。
   - **`音效`**：开启或关闭状态切换提示音。
7. **自动还原**：关闭锁血开关，或直接关闭修改器窗口，程序会自动将游戏内存中的原始指令完整还原。

### 从源码编译

需要 Windows 10/11 (x64) 环境，并在 `PATH` 中安装 MinGW-w64（含支持 C++17 的 `g++` 与 `windres`）：

```powershell
# 编译独立可执行文件：..\Realm of Ink Lock HP Trainer.exe
.\build.ps1

# 同时编译独立可执行文件与 build/ 下的测试程序
.\build.ps1 -BuildTests
.\build\test_core.exe
```

### 免责声明

> **仅限单人离线游玩使用。**  
> 本工具不修改任何游戏磁盘文件，关闭开关或退出程序时会自动还原游戏内存中的原始代码。
