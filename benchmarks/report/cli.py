"""CLI to regenerate summary.json, overview.svg, and report.html from saved B1 files."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from .html_report import render_html_report
from .stats import build_summary
from .svg_overview import render_overview_svg


def generate_reports(run_dir: Path, out_dir: Path) -> dict[str, Path]:
    """Generate summary.json, overview.svg, and report.html strictly from saved files."""
    run_dir = Path(run_dir)
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    summary = build_summary(run_dir)

    summary_path = out_dir / "summary.json"
    svg_path = out_dir / "overview.svg"
    html_path = out_dir / "report.html"

    summary_text = json.dumps(summary, sort_keys=True, separators=(",", ":"))
    summary_path.write_text(summary_text + "\n", encoding="utf-8")

    svg_text = render_overview_svg(summary)
    svg_path.write_text(svg_text, encoding="utf-8")

    html_text = render_html_report(summary)
    html_path.write_text(html_text, encoding="utf-8")

    return {
        "summary": summary_path,
        "svg": svg_path,
        "html": html_path,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Regenerate Gojupa B1 summary.json, overview.svg, and report.html offline."
    )
    parser.add_argument("input_dir", type=Path, help="Directory containing manifest.json & runs/")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=None,
        help="Output directory (defaults to input_dir)",
    )
    args = parser.parse_args(argv)
    out_dir = args.out_dir if args.out_dir is not None else args.input_dir
    outputs = generate_reports(args.input_dir, out_dir)
    for key, path in outputs.items():
        size_kb = path.stat().st_size / 1024.0
        print(f"wrote {key}: {path} ({size_kb:.1f} KiB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
