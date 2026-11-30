#!/usr/bin/env python3
"""Bridge between ParloCue (C++/Qt) and Microsoft Neural TTS via edge-tts."""

import argparse
import asyncio
import glob
import json
import os
import re
import sys


def _attach_known_venvs():
    home = os.path.expanduser("~")
    patterns = [
        os.path.join(home, ".local/share/parlocue/venv/lib/python*/site-packages"),
        os.path.join(home, ".local/share/recite/venv/lib/python*/site-packages"),
        os.path.join(home, ".local/share/pipx/venvs/edge-tts/lib/python*/site-packages"),
    ]
    for pattern in patterns:
        for path in glob.glob(pattern):
            if path not in sys.path:
                sys.path.insert(0, path)


_attach_known_venvs()


def _import_edge_tts():
    try:
        import edge_tts
        return edge_tts, None
    except ImportError as exc:
        return None, str(exc)


async def cmd_voices(edge_tts):
    voices = await edge_tts.list_voices()
    result = []
    for v in voices:
        tag = v.get("VoiceTag") or {}
        result.append({
            "shortName": v.get("ShortName", ""),
            "name": v.get("Name", ""),
            "friendlyName": v.get("FriendlyName", ""),
            "locale": v.get("Locale", ""),
            "gender": v.get("Gender", ""),
            "categories": tag.get("ContentCategories") or [],
            "personalities": tag.get("VoicePersonalities") or [],
        })
    print(json.dumps(result, ensure_ascii=False))


async def cmd_synthesize(edge_tts, text_file, voice, rate, pitch, out_path):
    with open(text_file, "r", encoding="utf-8") as f:
        text = f.read().strip()
    if not text:
        raise ValueError("Cannot synthesize empty text")

    tmp_path = out_path + ".part"
    last_exc = None
    for attempt in range(3):
        try:
            if os.path.exists(tmp_path):
                os.remove(tmp_path)
            communicate = edge_tts.Communicate(text, voice, rate=rate, pitch=pitch)
            await communicate.save(tmp_path)
            if os.path.exists(tmp_path) and os.path.getsize(tmp_path) > 0:
                os.replace(tmp_path, out_path)
                return
            last_exc = RuntimeError("edge-tts produced an empty audio file")
        except Exception as exc:
            last_exc = exc
        if attempt < 2:
            await asyncio.sleep(0.8 * (attempt + 1))

    if os.path.exists(tmp_path):
        os.remove(tmp_path)
    raise last_exc


def _heading_level_from_name(name):
    if not name:
        return 0
    norm = re.sub(r"\s+", " ", name.strip()).lower()
    if norm == "title":
        return 1
    if norm == "subtitle":
        return 2
    m = re.match(r"^heading\s*([1-6])$", norm)
    if m:
        return int(m.group(1))
    return 0


def _parse_docx_style_headings(zf, w_ns, ET):
    levels = {}
    if "word/styles.xml" not in zf.namelist():
        return levels
    styles_root = ET.fromstring(zf.read("word/styles.xml"))
    style_tag = f"{{{w_ns}}}style"
    style_id_attr = f"{{{w_ns}}}styleId"
    type_attr = f"{{{w_ns}}}type"
    name_tag = f"{{{w_ns}}}name"
    ppr_tag = f"{{{w_ns}}}pPr"
    outline_tag = f"{{{w_ns}}}outlineLvl"
    val_attr = f"{{{w_ns}}}val"

    for style in styles_root.iter(style_tag):
        if style.attrib.get(type_attr, "paragraph") != "paragraph":
            continue
        sid = style.attrib.get(style_id_attr, "")
        if not sid:
            continue
        lvl = 0
        name_el = style.find(name_tag)
        if name_el is not None:
            lvl = _heading_level_from_name(name_el.attrib.get(val_attr, ""))
        if lvl == 0:
            ppr = style.find(ppr_tag)
            if ppr is not None:
                ol = ppr.find(outline_tag)
                if ol is not None:
                    try:
                        raw_lvl = int(ol.attrib.get(val_attr, ""))
                        if 0 <= raw_lvl <= 5:
                            lvl = raw_lvl + 1
                    except ValueError:
                        pass
        if lvl > 0:
            levels[sid] = lvl
    return levels


def _paragraph_heading_level(p, w_ns, style_levels):
    ppr_tag = f"{{{w_ns}}}pPr"
    pstyle_tag = f"{{{w_ns}}}pStyle"
    outline_tag = f"{{{w_ns}}}outlineLvl"
    val_attr = f"{{{w_ns}}}val"

    ppr = p.find(ppr_tag)
    if ppr is None:
        return 0

    ol = ppr.find(outline_tag)
    if ol is not None:
        try:
            raw_lvl = int(ol.attrib.get(val_attr, ""))
            if 0 <= raw_lvl <= 5:
                return raw_lvl + 1
        except ValueError:
            pass

    pstyle = ppr.find(pstyle_tag)
    if pstyle is not None:
        sid = pstyle.attrib.get(val_attr, "")
        if sid in style_levels:
            return style_levels[sid]
        lvl = _heading_level_from_name(sid)
        if lvl > 0:
            return lvl
    return 0


def cmd_extract_docx(path):
    import zipfile
    import xml.etree.ElementTree as ET

    w_ns = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
    p_tag = f"{{{w_ns}}}p"
    t_tag = f"{{{w_ns}}}t"
    tab_tag = f"{{{w_ns}}}tab"
    br_tag = f"{{{w_ns}}}br"
    cr_tag = f"{{{w_ns}}}cr"

    with zipfile.ZipFile(path, "r") as zf:
        if "word/document.xml" not in zf.namelist():
            raise ValueError("Invalid Word document: missing word/document.xml")
        xml_bytes = zf.read("word/document.xml")
        style_levels = _parse_docx_style_headings(zf, w_ns, ET)

    root = ET.fromstring(xml_bytes)
    paragraphs = []
    for p in root.iter(p_tag):
        parts = []
        for elem in p.iter():
            if elem.tag == t_tag and elem.text:
                parts.append(elem.text)
            elif elem.tag == tab_tag:
                parts.append("\t")
            elif elem.tag in (br_tag, cr_tag):
                parts.append("\n")
        para = "".join(parts).strip()
        if para:
            heading_lvl = _paragraph_heading_level(p, w_ns, style_levels)
            if heading_lvl > 0 and not re.match(r"^#{1,6}\s+", para):
                para = ("#" * heading_lvl) + " " + para
            paragraphs.append(para)

    sys.stdout.write("\n\n".join(paragraphs))


def main():
    parser = argparse.ArgumentParser(description="ParloCue TTS bridge")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("check")
    sub.add_parser("voices")

    synth = sub.add_parser("synthesize")
    synth.add_argument("--text-file", required=True)
    synth.add_argument("--voice", required=True)
    synth.add_argument("--rate", default="+0%")
    synth.add_argument("--pitch", default="+0Hz")
    synth.add_argument("--out", required=True)

    extract_docx = sub.add_parser("extract-docx")
    extract_docx.add_argument("--file", required=True)

    args = parser.parse_args()

    if args.command == "extract-docx":
        try:
            cmd_extract_docx(args.file)
        except Exception as exc:
            print(str(exc), file=sys.stderr)
            return 1
        return 0

    edge_tts, err = _import_edge_tts()

    if args.command == "check":
        if edge_tts is None:
            print(json.dumps({"ok": False, "error": err}))
            return 1
        version = getattr(edge_tts, "__version__", "unknown")
        print(json.dumps({"ok": True, "version": version}))
        return 0

    if edge_tts is None:
        print(f"edge-tts Python package not found: {err}", file=sys.stderr)
        return 2

    try:
        if args.command == "voices":
            asyncio.run(cmd_voices(edge_tts))
        elif args.command == "synthesize":
            asyncio.run(cmd_synthesize(
                edge_tts, args.text_file, args.voice, args.rate, args.pitch, args.out
            ))
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
