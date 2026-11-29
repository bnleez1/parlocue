---
name: parlocue
description: Generate multi-voice spoken MP3 audio and individual speaker clips from scripts using ParloCue and Microsoft Neural Voices (edge-tts).
---

# ParloCue CLI

Use `parlocue` headlessly to validate scripts, list voices, and export combined MP3 files or per-line clips for Kdenlive.

## Commands

- `parlocue check [script.parlocue|script.recite|script.txt] --json`
  Verify `edge-tts` and `ffmpeg` availability and optionally validate a script file.
- `parlocue voices [--locale en-US] --json`
  List available Microsoft Neural Voices (same voices as Clipchamp).
- `parlocue export <script.parlocue|script.recite|script.txt> --output <out.mp3> [--clips-dir <dir>] [--by-speaker-dir <dir>] [--srt <out.srt>] [--chapters <out.txt>] [--bitrate 192] [--normalize] --json`
  Synthesize all lines, insert configured pauses, and export a combined `.mp3`, numbered per-line `.mp3` clips, per-speaker/section `.mp3` files, and/or synchronized `.srt` subtitles and chapter timestamps.
- `parlocue open [file]`
  Open the desktop GUI.

## Authoring `.parlocue` Projects

When generating a `.parlocue` JSON project with `N` distinct speakers used in `lines`, include **10 additional randomized English speaker voices** (`N + 10` speakers total) in the `speakers` array so the right-hand speaker panel always offers 10 ready-to-pick alternative voices:

1. Query English voices with `parlocue voices --locale en --json` and sample `N + 10` distinct voices (deduplicating base names such as `Andrew` / `AndrewMultilingual`).
2. Add the `N` active script speakers first, then append 10 additional speaker entries named after each voice's clean display name with `"autoPool": true`.
3. Opening any project in ParloCue also automatically ensures and refreshes 10 additional randomized voices beyond the active speakers in the script.
