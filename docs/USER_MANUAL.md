# ParloCue™ User Manual

**ParloCue™** turns lecture scripts, classroom listening activities, and multi-speaker dialogues into studio-ready `.mp3` audio, per-speaker sections, per-line clips, and synchronized `.srt` subtitles using Microsoft Neural Voices (`edge-tts`) — without copying lines one by one or stitching clips manually.

---

## Table of Contents

1. [Getting Started](#getting-started)
2. [Workspace Overview](#workspace-overview)
3. [Writing, Importing & Searching Scripts](#writing-importing--searching-scripts)
4. [Speakers, Randomized Voice Pool & Delivery Controls](#speakers-randomized-voice-pool--delivery-controls)
5. [Pronunciation Dictionary](#pronunciation-dictionary)
6. [Previewing, Playback & Caching](#previewing-playback--caching)
7. [Saving Projects & Exporting Audio, Subtitles & Chapters](#saving-projects--exporting-audio-subtitles--chapters)
8. [Keyboard Shortcuts](#keyboard-shortcuts)
9. [CLI, `.parlocue` Project Schema & Agent Skills](#cli-parlocue-project-schema--agent-skills)
10. [Local Files & Troubleshooting](#local-files--troubleshooting)

---

## Getting Started

### Installing ParloCue™

On Omarchy OS / Arch-based Linux, download a release package from [GitHub Releases](https://github.com/bnleez1/parlocue/releases) or clone the repository and run the installer:

```bash
git clone https://github.com/bnleez1/parlocue.git
cd parlocue
./bin/install
```

This builds the binary, installs `/usr/bin/parlocue`, and registers the desktop launcher entry so **ParloCue** appears in your application menu.

### Dependencies & First-Time Voice Engine Setup

ParloCue uses system tools rather than bundling heavy runtimes:

- **`edge-tts`** (Python package) — synthesizes Microsoft Neural Voices (internet connection required for synthesis and voice catalog refresh).
- **`ffmpeg` & `ffprobe`** (with `libmp3lame`) — stitches lines with exact pauses, probes clip durations, normalizes loudness, and exports `.mp3` files.
- **Optional document import tools**:
  - `.docx` import uses Python 3's standard library (built in).
  - `.pdf` import uses `pdftotext` (`poppler`).
  - Legacy `.doc` import uses LibreOffice (`soffice` / `libreoffice`).

If `edge-tts` is not detected on launch, a banner appears at the top of the window with an **Install Voices Engine** button. Clicking it creates a dedicated virtual environment at `~/.local/share/parlocue/venv` and installs `edge-tts` automatically. *(Existing `~/.local/share/recite/venv` or `pipx` environments are also detected and reused automatically.)*

### Launching ParloCue

- Open **ParloCue** from your application launcher, or
- Launch from a terminal (optionally opening a file immediately):
  ```bash
  parlocue
  parlocue path/to/lesson.parlocue
  parlocue open path/to/lesson.parlocue
  parlocue path/to/script.txt
  ```

---

## Workspace Overview

ParloCue uses a **resizable two-pane studio layout** that adapts to your desktop theme:

### 1. Top Toolbar
- **Script title**: Click to rename the project. A dot (`●`) next to the title indicates unsaved changes.
- **Paste Script**: Open the multi-speaker script parser/importer (`Ctrl+I`).
- **Import Word/PDF**: Extract text from `.docx`, `.doc`, or `.pdf` files directly into the script importer.
- **New / Open / Recent (`▾`) / Save / Close**: Manage `.parlocue` projects (and legacy `.recite` or `.txt` files). The **`▾`** arrow beside **Open** lists your 8 most recently opened or saved projects.
- **Pronunciations**: Open the **Pronunciation Dictionary** dialog (shows the active rule count when rules are configured).
- **Play Full / Stop**: Synthesize any uncached lines and play the full stitched script.
- **Export MP3…**: Open the audio, subtitle, and chapter export dialog (`Ctrl+E`).
- **Manual**: Open the bundled **ParloCue™ User Manual** right inside the app as an interactive popup PDF (with page navigation, zoom, fit-to-width, and an **Open External** button).
- **Theme Mode Toggle (`◐` / `☀` / `☾`)**: Click to cycle between **Auto (Follow Omarchy)**, **Light (Warm Latte)**, and **Dark** themes. Your choice persists across launches.
- **`?`**: Open the in-app keyboard shortcuts overlay.

### 2. Resizable Two-Pane Divider
- By default, the **left Script Timeline** takes up most of the window while the **right Speakers & Voices** studio sits cleanly at ~370 px.
- Hover over the vertical divider between the two columns to reveal the drag handle, then **click and drag** left or right to adjust the column widths to taste.

### 3. Left Pane — Script Timeline
- **Script Sub-bar**:
  - **+ Add Line**: Insert a blank line below the currently selected line (`Ctrl+L`).
  - **Undo (`↶`) / Redo (`↷`)**: Step backward or forward through edits (up to 50 undo states).
  - **Default pause (`−` / input / `+` / Apply to All)**: Type a pause directly (e.g. `1.2`, `1.2s`, `800ms`) or step in `0.2 s` increments (`0.0 s` to `15.0 s`). Click **Apply to All** to update every line.
  - **Find (`Ctrl+F`)**: Toggle the collapsible inline search bar with match count (`2 / 5`) and previous/next navigation.
  - **Live Stats**: Shows live line count, word count, and **estimated spoken duration** (`~M:SS`), dynamically accounting for speaker speed, cached clip durations, and configured pauses.
- **Line Cards**: Each line card displays:
  - Line number and a color-coded left strip matching its speaker (lines belonging to the currently selected speaker in the right panel are subtly outlined so you can spot them at a glance).
  - **Speaker pill (`▾`)**: Click to reassign the line to any speaker in your script or voice pool.
  - **Voice pill (`▾`)**: Click to open **Choose Neural Voice** and change that speaker's neural voice directly from the left column.
  - **Play Line (`▶` / `⏹`)**: Preview only this line (`Ctrl+Enter`).
  - **Play From Here (`⏭`)**: Preview continuously from this line to the end of the script (`Shift+Space`).
  - **Cache status dot**:
    - **Gray**: Not yet synthesized/cached.
    - **Accent color**: Currently synthesizing.
    - **Green**: Cached and ready for instant playback/export.
    - **Red**: Synthesis error (details appear underneath the line's text box).
  - **`Custom` badge**: Shown when the line has its own speed or pitch override.
  - **Pause controls (`−` / editable seconds / `+` / `▾`)**: Type any duration (`0.0 s` to `30.0 s`), nudge by `0.2 s`, or click **`▾`** for quick presets (`0.6 s normal`, `1.5 s beat`, `3.0 s section`, `5.0 s heading`).
  - **Actions (`⧉`, `↑`, `↓`, `×`)**: Duplicate (`Ctrl+D`), reorder (`Ctrl+Shift+↑/↓`), or delete the line.

### 4. Right Pane — Speakers & Voice Studio
- **Header (`Speakers & Voices`, `Randomize`, `+ Add`)**: Reroll voices across English dialects or manually add a custom speaker.
- **Bounded Scrollable Speaker List**: Displays all script speakers (solid color dot + line-count badge) followed by **10 additional randomized voice pool speakers** (ring dot + `Pool` badge), inside a compact scrollable list so the settings panel below always stays accessible.
  - Each row shows the speaker name, voice + locale + gender tag (e.g., `Sonia (en-GB) · F`), inline **`▶` Preview**, inline **`←` Assign to Selected Line**, and **`×` Remove**.
- **Sticky Inspector (Scrollable Below Divider)**:
  - **Selected Speaker Settings Card**: Edit speaker name, view/change neural voice, click **Test**, adjust **Speed** (with `-15%`, `0%`, `+15%` preset chips), **Pitch**, **Default pause for speaker**, and **Reassign all N lines to…** another speaker in one click.
  - **Line Override Card**: Override speed or pitch exclusively for the currently selected line.

### 5. Bottom Transport / Progress Bar
- Appears automatically during synthesis/export (with progress bar and **Cancel**) or playback (with **Play/Stop**, active line indicator, scrubbable timeline slider, and `elapsed / total` duration).

---

## Writing, Importing & Searching Scripts

### Drag-and-Drop Anywhere
Drag any `.parlocue`, `.recite`, `.txt`, `.md`, `.docx`, `.doc`, or `.pdf` file directly onto the ParloCue window:
- `.parlocue`, `.recite`, `.txt`, and `.md` files open directly.
- `.docx`, `.doc`, and `.pdf` files are automatically extracted and opened in **Paste or Import Script** so you can review speaker detection before importing.

### Script Format Rules (`Paste Script` / `Ctrl+I`)
- **Speaker prefixes**: Prefix lines with `Name: text` (Markdown bold such as `**Narrator:** text` is also stripped and recognized):
  ```text
  Narrator: Listen to a conversation between a student and an advisor.
  [pause 1.5s]
  Student: Hi, do you have a minute?
  Advisor: Sure, come on in.
  ```
  *Note: Prefixes like `http:`, `https:`, `ftp:`, and `note:` are ignored so URLs and notes are never misread as speaker names.*
- **Paragraphs & blank lines**:
  - Consecutive lines without a new speaker prefix join into one line card.
  - Blank lines start a new line card.
- **Inline pause tags**: Put a pause tag on its own line to set the pause duration after the preceding line:
  ```text
  [pause 5s]
  ```
  Supported forms: `[pause 2s]`, `(pause: 1.5s)`, `[pause=500ms]`, `[pause 3 sec]`, and `[pause 2.5 seconds]` (`0` to `30 s`).

### Import Options
- **Auto-detect speakers (`Name: text`)**: Automatically creates speakers and maps lines.
- **Default speaker**: Speaker used for lines without a prefix (or all lines if auto-detect is off).
- **Remove asterisks and formatting symbols**: Automatically strips asterisks (`*`, `**`), Markdown headings/bullets/blockquotes (`#`, `- `, `>`), backticks, underscores, tildes, and other interfering symbols so TTS does not read punctuation names aloud (on by default).
- **Replace current script**: Checked replaces the timeline cleanly with the imported script (plus 10 fresh randomized pool voices); unchecked appends lines (`Append Lines`).
- **Randomize voices (varied accents)**: Assigns distinct English neural voices across different dialects, respecting gender hints in names and roles (e.g., `Man`, `Woman`, `Waitress`, `Waitor`, `Grandpa`, `Chloe`, `Lucas`, `Daniel`, `Mia`).

### Finding Text in Long Scripts
Press **`Ctrl+F`** (or click **Find** in the script sub-bar) to search across all line cards. Matching cards highlight with an accent border, and **`Enter`** / **`↓`** / **`↑`** jump directly to each match. Press **`Esc`** to close the search bar.

---

## Speakers, Randomized Voice Pool & Delivery Controls

### Automatic +10 Randomized Voice Pool
Every time you launch ParloCue, create a new project, open a file, or import a script, ParloCue counts the **`N` distinct speakers used in the main script column** and automatically ensures **`N + 10` speakers** appear in the right-hand **Speakers & Voices** list:
- Fresh project (`Narrator`) → **11 speakers** (`Narrator` + 10 randomized voices).
- 5-lecture TOEFL script → **15 speakers** (5 lecture speakers + 10 randomized voices).
- Each launch or reopen refreshes untouched `Pool` voices with a **new randomized set of distinct English voice names and accents**, without ever accumulating duplicates across saves.
- **Using a pool voice**:
  - Click **`▶`** on any pool card to audition it immediately.
  - Click **`←`** on any pool card to assign it to the currently selected line in the left column (or select it from a line's speaker dropdown).
  - Assigning or editing a pool voice automatically promotes it into a permanent project speaker and appends a fresh randomized replacement so 10 extra voices remain available.

### Choosing Voices Manually & Randomizing
1. Click **Change Voice…** in the Speaker Settings card (or click the **Voice pill** directly on any line card in the left column).
2. Filter by **Search** (name, accent, or personality), **Locale** (`English`, `en-US`, `en-GB`, `en-AU`, `All Languages`), **Gender**, or **Favorites (`★`)**.
3. Click **Refresh** to fetch the full online Microsoft Neural Voice catalog (18 English voices built in offline; 47 English voices across 14 dialects and 300+ global voices once refreshed).
4. Click **Randomize** in the **Speakers & Voices** header at any time to reroll voices for script speakers (keeping names and gender hints) and refresh all pool voices with brand-new names and accents (`Ctrl+Z` undoes).

### Speed, Pitch, Pauses & Line Overrides
- **Speed**: `-50%` (`0.50x`) to `+100%` (`2.00x`) in `5%` steps, plus one-click **`-15%`**, **`0%`**, and **`+15%`** preset chips.
- **Pitch**: `-50 Hz` to `+50 Hz` in `2 Hz` steps (with a **Reset** button whenever non-zero).
- **Default pause for speaker**: `0.0 s` to `5.0 s` applied to new lines added for that speaker.
- **Reassign all N lines to…**: Swap every line spoken by the selected speaker to another speaker in one click (undoable with `Ctrl+Z`).
- **Line Override**: Check **Override speed for this line** or **Override pitch for this line** to adjust delivery on a single line without altering the speaker's settings.

---

## Pronunciation Dictionary

Click **Pronunciations** in the top toolbar to customize how acronyms, names, or technical terms are spoken (for example: `TOEFL → toh-full`, `SQL → sequel`, `m/s → meters per second`).

- **Global (`~/.cache/parlocue/pronunciations.json`)**: Applies automatically across all projects.
- **This Project**: Saved inside the `.parlocue` file (`"pronunciations"` array) and takes precedence over global rules when both define the same term.
- **Whole word**: Enabled by default so replacing `TOEFL` does not alter longer words containing those letters.
- **Clean transcripts**: Pronunciation rules apply **only during TTS synthesis** (and automatically update the cache key for affected lines). Your editable script text and exported `.srt` subtitles stay completely untouched.

---

## Previewing, Playback & Caching

- **Single line**: Click **`▶`** on a line card or press **`Ctrl+Enter`**.
- **Play from selected line**: Click **`⏭`** on any line card or press **`Shift+Space`** to preview from that line through the end of the script.
- **Full script**: Click **Play Full** or press **`Space`** / **`Ctrl+Space`**. ParloCue highlights and scrolls along with each active line during playback.
- **Voice preview**: Click **`▶`** on any right-pane speaker chip or **Test** in Speaker Settings.
- **Stop / Cancel**: Press **`Esc`** at any time.
- **Smart Clip Caching**: Synthesized audio clips are cached under `~/.cache/parlocue/clips/` by `(spoken_text, voice, rate, pitch)`. Editing a single line or pronunciation rule only re-synthesizes affected lines; unchanged lines stay green and instant.

---

## Saving Projects & Exporting Audio, Subtitles & Chapters

### Saving Projects (`.parlocue`)
- **`Ctrl+S`** saves to the current file (or opens Save As for a new script); **`Ctrl+Shift+S`** always prompts for a new path.
- Stores title, default pause, speakers (including `"autoPool": true` flags on untouched pool entries), lines, line overrides, and project-specific pronunciation rules.
- Legacy `.recite` files remain fully readable.
- Closing, opening another file, or starting a new project with unsaved changes (`●`) prompts to Save or Discard.

### Exporting Audio (`Export MP3…` / `Ctrl+E`)

1. **Export Modes**
   - **Combined final `.mp3` (with all pauses)**: Stitches the entire script into one `.mp3` with exact silence gaps.
   - **Individual `.mp3` clips per line (for Kdenlive)**: Exports numbered clips (`001_Narrator.mp3`, `002_Student.mp3`, …) into a chosen folder.
   - **Both combined `.mp3` and individual clips**: Exports both in one pass.
   - **One `.mp3` per speaker/section**: Groups contiguous lines by the same speaker into stitched files (`01_Lecture_1.mp3`, `02_Lecture_2.mp3`, …) — ideal for splitting multi-lecture packages into separate audio files automatically.
2. **MP3 Bitrate**: `128 kbps`, `192 kbps` (default), or `320 kbps` (44.1 kHz stereo via `libmp3lame`).
3. **Normalize loudness (`-14 LUFS`)**: Optional `ffmpeg` `loudnorm` pass (`I=-14:TP=-1.5:LRA=11`) for YouTube and consistent classroom playback levels.
4. **Synchronized Subtitles & Chapters** *(available with Combined or Both modes)*:
   - **Also export synchronized subtitles (`.srt`)**: Writes `<output>.srt` timed using exact `ffprobe` clip durations and configured pauses.
   - **Also export chapter timestamps (`_chapters.txt`)**: Writes `<output>_chapters.txt` with YouTube/Kdenlive-ready `M:SS` / `H:MM:SS` chapter markers at speaker transitions and long-pause (`≥ 3 s`) headings.

---

## Keyboard Shortcuts

Press **`?`** or **`F1`** at any time to display the in-app shortcut overlay.

| Shortcut | Action |
| --- | --- |
| `Space` / `Ctrl+Space` | Play or stop full script preview |
| `Shift+Space` | Play from selected line to end |
| `Ctrl+Enter` | Play selected line |
| `Ctrl+I` | Paste or import a script |
| `Ctrl+L` | Add a new line after selection |
| `Ctrl+D` | Duplicate selected line |
| `Alt+S` | Cycle speaker for selected line |
| `Ctrl+Shift+↑` / `Ctrl+Shift+↓` | Move selected line up or down |
| `Ctrl+F` | Find text in script |
| `Ctrl+N` | New project |
| `Ctrl+O` | Open `.parlocue`, `.recite`, or `.txt` script |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As |
| `Ctrl+E` | Export MP3s, clips, subtitles, or chapters |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Esc` | Close Find bar, cancel synthesis/export, or stop playback |
| `?` / `F1` | Show or hide keyboard shortcuts |
| `Q` / `Ctrl+Q` | Quit ParloCue |

*(Single-key shortcuts like `Space`, `Shift+Space`, `?`, `Q`, and timeline `Undo`/`Redo` pause automatically while typing inside a text box.)*

---

## CLI, `.parlocue` Project Schema & Agent Skills

### Headless CLI Commands

```bash
# Verify edge-tts, ffmpeg, and optionally validate a project/script file
parlocue check [script.parlocue|script.recite|script.txt] [--json]

# List available Microsoft Neural Voices (filterable by locale prefix)
parlocue voices [--locale en] [--json]

# Export combined MP3, per-line clips, per-speaker sections, .srt subtitles, and/or chapters
parlocue export <file> \
  [--output out.mp3] \
  [--clips-dir ./clips] \
  [--by-speaker-dir ./sections] \
  [--srt out.srt] \
  [--chapters out_chapters.txt] \
  [--bitrate 192] [--normalize] [--json]

# Install the bundled agent skill to ~/.agents/skills/parlocue/SKILL.md
parlocue skill install

# Open the desktop GUI (optionally loading a file)
parlocue [open] [file.parlocue|file.recite|script.txt]
```

### `.parlocue` JSON Project Schema (`version: 1`)

```json
{
  "version": 1,
  "title": "Week 16 Lectures",
  "defaultPauseMs": 600,
  "pronunciations": [
    { "match": "TOEFL", "replacement": "toh-full", "wholeWord": true }
  ],
  "speakers": [
    {
      "id": "s1",
      "name": "Lecture 1 (Thomas)",
      "voice": "en-GB-ThomasNeural",
      "rate": 0,
      "pitch": 0,
      "defaultPauseMs": 600,
      "color": "#4ECDC4"
    },
    {
      "id": "s6",
      "name": "Natasha",
      "voice": "en-AU-NatashaNeural",
      "rate": 0,
      "pitch": 0,
      "defaultPauseMs": 600,
      "color": "#FFD60A",
      "autoPool": true
    }
  ],
  "lines": [
    {
      "id": "l1",
      "speakerId": "s1",
      "text": "Lecture 1: Glacial Valleys",
      "pauseMs": 5000,
      "hasRateOverride": false,
      "rateOverride": 0,
      "hasPitchOverride": false,
      "pitchOverride": 0
    }
  ]
}
```

When generating `.parlocue` files from scripts or AI agent skills, include **`N + 10` speakers** (`N` active speakers referenced by `lines` plus 10 randomized English voices marked with `"autoPool": true`). Opening any `.parlocue` file in ParloCue also automatically ensures and refreshes 10 randomized voice pool entries.

---

## Local Files & Troubleshooting

### Local Data & Cache Paths

- **`~/.cache/parlocue/clips/`** — Cached per-line synthesized `.mp3` clips.
- **`~/.cache/parlocue/voices.json`** — Cached Microsoft Neural Voice catalog from **Refresh**.
- **`~/.cache/parlocue/favorites.json`** — Starred favorite voices.
- **`~/.cache/parlocue/recent.json`** — Recently opened/saved project paths (up to 8).
- **`~/.cache/parlocue/pronunciations.json`** — Global pronunciation dictionary rules.
- **`~/.cache/parlocue/theme_mode`** — Persisted theme preference (`auto`, `light`, or `dark`).
- **`~/.local/share/parlocue/venv/`** — Managed Python virtual environment for `edge-tts`.

### Common Issues

- **"edge-tts is not installed yet" banner**: Click **Install Voices Engine**, or verify `edge-tts` is installed in `~/.local/share/parlocue/venv`, `pipx`, or system Python.
- **"ffmpeg / ffprobe not found" banner**: Install `ffmpeg` (`sudo pacman -S ffmpeg` on Arch/Omarchy).
- **PDF or `.doc` import reports a missing tool**: Install `poppler` (`pdftotext`) for PDFs or LibreOffice (`soffice`) for legacy `.doc` files; `.docx` works out of the box with Python 3.
- **Red cache dot / synthesis error**: Check your internet connection (`edge-tts` calls Microsoft's online TTS endpoint). ParloCue automatically retries transient network errors up to 3 times and displays the failing line details below the text box.
- **Line has no sound when clicking `▶`**: Make sure the line has non-whitespace text; blank lines are skipped during playback and export.

---

## Feedback & Suggestions

Have comments on how you use ParloCue™ or ideas for improvements? Share your feedback, feature requests, or bug reports on [GitHub Issues](https://github.com/bnleez1/parlocue/issues).

*ParloCue™ is a personal, independent open-source project and has no affiliation with, endorsement from, or sponsorship by any institution, employer, organization, or third-party company or service. The MIT License applies to code only and does not grant trademark rights to the ParloCue™ name or logo; see [TRADEMARK.md](../TRADEMARK.md).*
