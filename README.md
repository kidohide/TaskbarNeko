<p align="right"><strong>English</strong> &nbsp;·&nbsp; <a href="README.ja.md" lang="ja">日本語</a></p>

<p align="center">
  <img src="resource/cat_walk.gif" width="160" alt="Silhouette of a walking cat">
</p>

<h1 align="center">TaskbarNeko</h1>

<p align="center">
  <img src="TaskbarNeko-preview.gif" alt="TaskbarNeko in action on the Windows taskbar">
</p>

<p align="center">
  <strong>A little cat on your Windows taskbar.</strong><br>
  The busier your CPU, the faster it runs.
</p>

<p align="center">
  <strong><a href="https://github.com/kidohide/TaskbarNeko/releases/download/v1.0/TaskbarNeko-v1.0-windows-x64.zip">Download v1.0 · Windows x64</a></strong> &nbsp;·&nbsp;
  <a href="#quick-start">Quick start</a> &nbsp;·&nbsp;
  <a href="#build-from-source">Build from source</a>
</p>

## Release v1.0

[**TaskbarNeko-v1.0-windows-x64.zip**](https://github.com/kidohide/TaskbarNeko/releases/download/v1.0/TaskbarNeko-v1.0-windows-x64.zip)  ·  [Release notes and SHA-256](https://github.com/kidohide/TaskbarNeko/releases/tag/v1.0)

The portable Windows x64 ZIP includes `TaskbarNeko.exe` and English and Japanese READMEs. All 12 animations and the icon are built into the executable.

## Quick start

Extract the ZIP to a folder of your choice and run **`TaskbarNeko.exe`**. The cat appears on your primary taskbar. No installation is required.

- **Drag** the cat along the taskbar. Clicks on the transparent area pass through.
- **Right-click** to choose **Black Cat** or **White Cat**. Try white on a dark taskbar.
- **Start with Windows** in the right-click menu launches the cat the next time you sign in. Select it again to turn it off.
- **About TaskbarNeko** in the right-click menu shows the version, copyright and a link to the project on GitHub.
- **Quit** by right-clicking the cat and choosing **Exit TaskbarNeko**.

The menu follows your Windows display language. It uses Japanese on Japanese systems and English everywhere else.

Only one cat runs per Windows session. Launching TaskbarNeko again leaves the running cat in place.

**Going fullscreen?** The cat hides and pauses when an app covers the primary taskbar. It resumes in place when the taskbar returns. A fullscreen app on another monitor won't interrupt it.

## How the cat moves

The cat changes its activity based on CPU usage. It finishes the current loop before switching.

| CPU usage | Activity |
| --- | --- |
| Below 10% | Rest |
| 10% to &lt;30% | Walk |
| 30% to &lt;50% | Brisk walk |
| 50% to &lt;80% | Run |
| 80% to 100% | Sprint |

At rest, the cat picks from eight animations, including yawning, washing its face and kneading. It never repeats the same one twice in a row.

<details>
<summary>Animation files</summary>

The four gaits use `cat_walk.gif`, `cat_brisk_walk.gif`, `cat_run.gif` and `cat_sprint.gif` in [resource](resource/). To add a resting animation, put a GIF in [resource/cat_relax](resource/cat_relax/) and rebuild.

</details>

## Position and preferences

Automatic startup is off by default. Turning it on creates `TaskbarNeko.lnk` in your Windows Startup folder, pointing to the running executable. If you move the EXE, launch it from its new location and enable startup again.

Drag left or right on a horizontal taskbar, or up and down on a vertical one. The cat stays upright and remembers its relative position when the taskbar moves or changes size.

<details>
<summary>Taskbar sizing and fullscreen behavior</summary>

| Taskbar edge | Animation size | Alignment |
| --- | --- | --- |
| Top or bottom | 80% of the taskbar height | Centered vertically |
| Left or right | 90% of the taskbar width | Centered horizontally |

The app preserves the aspect ratio, includes the GIF margins and rounds to whole pixels. It checks taskbar visibility when you switch apps and about once a second for changes such as F11 or auto-hide. Maximizing a window leaves the cat visible if the taskbar is still in view.

</details>

<details>
<summary>Settings file and defaults</summary>

On first launch, TaskbarNeko creates `%LOCALAPPDATA%\TaskbarNeko\設定.ini`. The filename is the same in both languages. The app saves your color choice and the position where you release the cat, then restores both on startup.

```ini
[TaskbarNeko]
Color=Black
Position=7200
```

- `Color` accepts `Black` or `White`.
- `Position` runs from `0` at the left or top to `10000` at the right or bottom. The default is 72% of the available travel.

Quit the app before editing the file and save it as UTF-8. Missing or invalid values fall back to their individual defaults. The app leaves any legacy registry settings untouched.

</details>

## Build from source

Install Visual Studio with **Desktop development with C++**, the Windows SDK and **C++ CMake tools for Windows**. From the repository root, run the following in PowerShell.

```powershell
.\build.cmd
```

The script embeds the GIFs and produces a single x64 Release file, **`dist\TaskbarNeko.exe`**.

Tested with Visual Studio 2026 Community, MSVC x64 and Windows SDK 10.0.26100.0.

<details>
<summary>How 640 frames fit inside the executable</summary>

- [PackGifs](tools/PackGifs.cpp) uses Windows Imaging Component to composite each 1200 × 660 GIF, respecting frame offsets, transparency and disposal. Pixels with luminance `0.299R + 0.587G + 0.114B` below 128 become opaque. The rest become transparent.
- [Animation.h](src/Animation.h) resizes the masks to 128 pixels tall with Lanczos-3 and retains 8-bit alpha. The x64 SSE2 path processes four rows or up to 16 columns at a time and skips fully transparent strips.
- [MaskEncoder.h](tools/MaskEncoder.h) combines runs of solid pixels with context-based rANS compression. The build verifies lossless decoding before embedding the masks and frame timings in `cats.bin`.
- [FrameCache.h](src/FrameCache.h) decodes each clip on first use and caches its frames at display size in a 32-bit DIB. A shared width keeps the window steady. White uses premultiplied alpha for smooth edges.
- [TaskbarNeko.cpp](src/TaskbarNeko.cpp) waits for frame deadlines or window messages. It reuses periodic timers for steady whole-millisecond intervals and corrects drift of 1 ms or more. Each update passes the frame size and source position to `UpdateLayeredWindow`.

</details>

## How the cat came to life

The walking cat at the top of this page is `cat_walk.gif`, the same animation the app uses.

I used ChatGPT and Codex to create the animations and app icon. For each pose, I started with a C++ motion sketch, generated an image of a house cat in that pose, then traced the silhouette and smoothed the transitions between frames.

## License

Copyright (c) 2026 Hideyuki KIDO · [zlib License](LICENSE) · SPDX `Zlib`

You may use, modify and redistribute TaskbarNeko, including commercially. You can share the executable on its own. Do not misrepresent the origin of the software. When distributing source code, keep the license notice intact and clearly mark any modified versions.

The license covers the project’s code, documentation and original artwork, including the cat animations and app icon, to the extent that the author holds the rights.
