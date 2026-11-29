<h1><img src="pkgbuild/parlocue.svg" width="40" height="40" alt="ParloCue™ logo" align="absmiddle" /> ParloCue™</h1>

![ParloCue™](screenshot.png)

**ParloCue™** turns audio scripts for English listening and dialogue practice into spoken `.mp3` files using neural text-to-speech voices (`edge-tts`) — without copying lines one by one or stitching clips manually in Kdenlive.

Built using Vibe Code on Omarchy OS.

---

## Features

- **Neural Voices Across Dialects & Automatic Voice Pool**: Browse, filter, favorite, and audition 47+ English and 300+ multilingual neural voices across 14+ English locales. Every project automatically includes **10 additional randomized voices** (`N + 10`) in a bounded scrollable right-hand panel with one-click **`▶` audition** and **`←` assign**.
- **Lectures, Dialogues & Word/PDF/Drag-and-Drop Import**: Paste scripts (`Narrator:`, `Student:`, `[pause 1.5s]`), import `.docx` / `.doc` / `.pdf` documents, or drag-and-drop files directly onto the window, with gender-aware voice randomization.
- **Voice, Speed, Pitch, Pauses & Pronunciation Dictionary**: Adjust rate (`-50%` to `+100%` plus `-15% / 0% / +15%` presets), pitch (`-50Hz` to `+50Hz`), per-line pause presets (`0.6s / 1.5s / 3s / 5s`), batch speaker reassignment, and global + per-project pronunciation overrides (e.g., `TOEFL → toh-full`).
- **Resizable Studio Workspace & Follow-Omarchy Theme**: Drag the split divider to resize the timeline and voice studio, switch between **Auto (Follow Omarchy)**, **Light**, and **Dark** themes, search with `Ctrl+F`, and monitor live estimated runtime (`~M:SS`).
- **Instant Caching, Play From Here & Flexible Exports**: Preview a single line (`Ctrl+Enter`), from any line to the end (`Shift+Space`), or the full script (`Space`). Export a combined `.mp3` (with optional `-14 LUFS` normalization, synchronized **`.srt` subtitles**, and **`_chapters.txt` timestamps**), **one `.mp3` per speaker/section**, and/or numbered per-line clips for Kdenlive.
- **Save, Recent Projects & Headless CLI**: Save `.parlocue` projects (with legacy `.recite` compatibility), jump back via **Recent (`▾`)**, or automate exports from scripts and AI agent skills via the `parlocue` CLI.

---

## Prerequisites

Before installing and running this application, ensure your system meets the following requirements:

- **Operating System:** Omarchy OS (or compatible Arch-based Linux distribution)
- **Runtime Dependencies:** `qt6-base`, `qt6-declarative`, `qt6-multimedia`, `qt6-wayland`, `ffmpeg`, `python`, `xdg-desktop-portal` (plus the `edge-tts` Python package, which can also be installed from within the app)
- **Build Dependencies:** `gcc`, `make`, `qmake6` (included in `qt6-base`)
- **Git**

---

## Installation

### Option 1: Download a Release Package

Download a packaged release from **[GitHub Releases](https://github.com/bnleez1/parlocue/releases)** and install the Arch package with `pacman -U parlocue-*.pkg.tar.zst`.

### Option 2: Build & Install from Source

1. Clone the repository:

```bash
git clone https://github.com/bnleez1/parlocue.git
cd parlocue
```

2. Build and run tests:

```bash
./bin/build
./bin/test
```

3. Install the Arch package (`pkgbuild/PKGBUILD`):

```bash
./bin/install
```

---

## Usage

Launch the desktop application from your app launcher or terminal (`parlocue`), or run the built binary directly (`./build/parlocue`).

See the full **[User Manual](docs/USER_MANUAL.md)** (or download the **[PDF version](docs/ParloCue_User_Manual.pdf)**, also accessible in-app via the **Manual** toolbar button) for a step-by-step guide to script formatting, the randomized voice pool, pronunciation rules, speaker/voice controls, line overrides, MP3/subtitle exporting, and troubleshooting.

### Keyboard Shortcuts

| Shortcut | Action |
| --- | --- |
| `Space` / `Ctrl+Space` | Play or stop full script preview |
| `Shift+Space` | Play from selected line to end |
| `Ctrl+Enter` | Play selected line |
| `Ctrl+I` | Paste or import a script |
| `Ctrl+L` | Add a new line after selection |
| `Ctrl+D` | Duplicate selected line |
| `Alt+S` | Cycle speaker for selected line |
| `Ctrl+Shift+↑` / `↓` | Move selected line up or down |
| `Ctrl+F` | Find text in script |
| `Ctrl+N` | New project |
| `Ctrl+O` | Open `.parlocue`, `.recite`, or `.txt` script |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As |
| `Ctrl+E` | Export MP3s, clips, subtitles, or chapters |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Esc` | Close Find bar, cancel work, or stop playback |
| `?` / `F1` | Show keyboard shortcuts |
| `Q` / `Ctrl+Q` | Quit |

### CLI & Agent Usage

```sh
parlocue check [script.parlocue] --json
parlocue voices --locale en --json
parlocue export lesson.parlocue --output lesson.mp3 --by-speaker-dir ./sections --srt lesson.srt --chapters chapters.txt --json
parlocue skill install
```

---

## Feedback & Suggestions

Comments, real-world use cases, and improvement ideas are welcome! Feel free to open an issue on [GitHub Issues](https://github.com/bnleez1/parlocue/issues) to:

- Share how you are using ParloCue™ (for example, classroom listening activities, podcasts, or content creation)
- Suggest new features, workflow improvements, or UI refinements
- Report bugs or unexpected behavior

---

## Contributing

Contributions are welcome! To keep the project aligned with its core goals, direct push access to the `main` branch is restricted. Please follow the pull request workflow:

1. Fork the repository.
2. Create a new feature branch (`git checkout -b feature/your-feature-name`).
3. Commit your changes (`git commit -m "Add description of your changes"`).
4. Push to your branch (`git push origin feature/your-feature-name`).
5. Open a Pull Request for review and testing.

---

## License, Trademark & Third-Party Notices

- **Code License (MIT):** The source code and documentation in this repository are licensed under the MIT License. See the [LICENSE](LICENSE) file for details.
- **Trademark & Brand Assets Notice:** **ParloCue™** and the ParloCue Cue Brackets icon ([`pkgbuild/parlocue.svg`](pkgbuild/parlocue.svg)) are **All Rights Reserved** and are **not** licensed under the MIT License (neither trademark rights nor copyright permissions in the logo artwork are granted for forks or derivative brands). Forked code must be rebranded with a distinct name and icon; see [TRADEMARK.md](TRADEMARK.md) for full brand boundaries.
- **Adapted Patterns:** Theming, translation, and portal file-picker patterns are adapted from Omacut and Monologue (Copyright © David Heinemeier Hansson, MIT License).
- **External Dependencies:** ParloCue™ invokes system-installed [Qt 6](https://www.qt.io/), [FFmpeg](https://ffmpeg.org/), and the third-party [`edge-tts`](https://github.com/rany2/edge-tts) Python package as external tools rather than bundling them.
- **Disclaimer:** ParloCue™ is a personal, independent open-source project and has no affiliation with, endorsement from, or sponsorship by any institution, employer, organization, or third-party company or service (including Microsoft). All views, features, and code are solely those of the author/contributors. Voice synthesis relies on Microsoft's online Edge Read Aloud service via `edge-tts`; users are responsible for complying with applicable service terms and copyright laws for any scripts they input or audio they distribute.
