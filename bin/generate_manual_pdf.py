#!/usr/bin/env python3
"""Generate docs/ParloCue_User_Manual.pdf from docs/USER_MANUAL.md."""

from pathlib import Path
import re
import markdown
import weasyprint


ROOT = Path(__file__).resolve().parent.parent
MD_PATH = ROOT / "docs" / "USER_MANUAL.md"
SVG_PATH = ROOT / "pkgbuild" / "parlocue.svg"
PDF_PATH = ROOT / "docs" / "ParloCue_User_Manual.pdf"


def slugify(value: str, separator: str = "-") -> str:
    value = re.sub(r"[^\w\s-]", "", value.lower()).strip()
    return re.sub(r"[-\s]+", separator, value)


def main() -> None:
    md_text = MD_PATH.read_text(encoding="utf-8")

    # Strip the top H1 so we can render a dedicated branded cover header instead.
    md_body = re.sub(r"^#\s+ParloCue™ User Manual\s*\n+", "", md_text, count=1)

    html_body = markdown.markdown(
        md_body,
        extensions=["tables", "fenced_code", "toc"],
        extension_configs={"toc": {"slugify": slugify}},
    )

    svg_markup = SVG_PATH.read_text(encoding="utf-8") if SVG_PATH.exists() else ""

    html_doc = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>ParloCue™ User Manual</title>
<style>
  @page {{
    size: letter;
    margin: 0.72in 0.72in 0.78in 0.72in;
    @top-right {{
      content: "ParloCue™ User Manual";
      font-family: "Inter", "DejaVu Sans", sans-serif;
      font-size: 8.5pt;
      color: #6b5d56;
    }}
    @bottom-left {{
      content: "Multi-Voice Neural Audio Script Studio";
      font-family: "Inter", "DejaVu Sans", sans-serif;
      font-size: 8.5pt;
      color: #6b5d56;
    }}
    @bottom-right {{
      content: "Page " counter(page) " of " counter(pages);
      font-family: "Inter", "DejaVu Sans", sans-serif;
      font-size: 8.5pt;
      color: #6b5d56;
    }}
  }}
  @page :first {{
    @top-right {{ content: none; }}
  }}
  body {{
    font-family: "Inter", "Noto Sans", "DejaVu Sans", sans-serif;
    font-size: 9.8pt;
    line-height: 1.5;
    color: #1e1717;
  }}
  .hero {{
    display: flex;
    align-items: center;
    gap: 14px;
    padding: 16px 18px;
    margin-bottom: 18px;
    background: linear-gradient(135deg, #f5efea 0%, #e8dfda 100%);
    border: 1px solid #d4c7bf;
    border-left: 5px solid #2b6f8f;
    border-radius: 6px;
  }}
  .hero-logo svg {{
    width: 44px;
    height: 44px;
    display: block;
  }}
  .hero-title {{
    margin: 0;
    font-size: 20pt;
    font-weight: 700;
    color: #1e1717;
    letter-spacing: -0.02em;
  }}
  .hero-sub {{
    margin: 3px 0 0 0;
    font-size: 9.5pt;
    color: #5e5050;
  }}
  h2 {{
    font-size: 13.5pt;
    font-weight: 700;
    color: #1e4f68;
    margin-top: 20px;
    margin-bottom: 8px;
    padding-bottom: 4px;
    border-bottom: 1.5px solid #d4c7bf;
    page-break-after: avoid;
  }}
  h3 {{
    font-size: 10.8pt;
    font-weight: 700;
    color: #2f2525;
    margin-top: 13px;
    margin-bottom: 5px;
    page-break-after: avoid;
  }}
  p {{
    margin: 0 0 8px 0;
  }}
  ul, ol {{
    margin: 4px 0 10px 0;
    padding-left: 20px;
  }}
  li {{
    margin-bottom: 4px;
  }}
  hr {{
    border: none;
    border-top: 1px solid #e2d8d2;
    margin: 14px 0;
  }}
  a {{
    color: #1e5f80;
    text-decoration: none;
  }}
  code {{
    font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace;
    font-size: 8.6pt;
    background: #f0e8e3;
    color: #2b2121;
    padding: 1px 4px;
    border-radius: 3px;
  }}
  pre {{
    background: #231f1e;
    color: #f5efea;
    padding: 10px 12px;
    border-radius: 5px;
    font-size: 8.4pt;
    line-height: 1.42;
    overflow-wrap: break-word;
    white-space: pre-wrap;
    page-break-inside: avoid;
    margin: 8px 0 12px 0;
  }}
  pre code {{
    background: transparent;
    color: inherit;
    padding: 0;
    font-size: 8.4pt;
  }}
  table {{
    width: 100%;
    border-collapse: collapse;
    margin: 10px 0 14px 0;
    font-size: 9pt;
    page-break-inside: auto;
  }}
  tr {{
    page-break-inside: avoid;
  }}
  th {{
    background: #efe7e2;
    color: #1e1717;
    font-weight: 700;
    text-align: left;
    padding: 6px 9px;
    border: 1px solid #d4c7bf;
  }}
  td {{
    padding: 5.5px 9px;
    border: 1px solid #dfd5cf;
    vertical-align: top;
  }}
  tbody tr:nth-child(even) {{
    background: #faf6f3;
  }}
  em {{
    color: #4f4343;
  }}
</style>
</head>
<body>
  <div class="hero">
    <div class="hero-logo">{svg_markup}</div>
    <div>
      <h1 class="hero-title">ParloCue™ User Manual</h1>
      <p class="hero-sub">Multi-Voice Neural Audio Script Studio · Lectures, Dialogues, Subtitles &amp; CLI</p>
    </div>
  </div>
  {html_body}
</body>
</html>
"""

    weasyprint.HTML(string=html_doc, base_url=str(ROOT / "docs")).write_pdf(str(PDF_PATH))
    print(f"Generated {PDF_PATH} ({PDF_PATH.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
