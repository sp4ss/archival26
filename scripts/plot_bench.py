#!/usr/bin/env python3
"""Render benchmark JSON as a dependency-free SVG comparison plot."""

import json
import pathlib
import sys


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: plot_bench.py INPUT_JSON OUTPUT_SVG")
    data = json.loads(pathlib.Path(sys.argv[1]).read_text())
    samples = data["samples"]
    width, height = 920, 520
    left, top, plot_width, plot_height = 100, 64, 760, 360
    values = [sample["median_ns"] for sample in samples]
    maximum = max(values) * 1.12
    bar_width = plot_width / len(samples) * 0.56
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
        f'viewBox="0 0 {width} {height}" role="img" aria-labelledby="title desc">',
        '<title id="title">Parser stage median latency</title>',
        '<desc id="desc">Median nanoseconds per benchmark operation for three parser stages.</desc>',
        '<style>text{font-family:-apple-system,BlinkMacSystemFont,Segoe UI,sans-serif;fill:#202124}'
        '.axis{stroke:#8b8f97;stroke-width:1}.grid{stroke:#e1e4e8;stroke-width:1}'
        '.bar{fill:#356ae6}.label{font-size:14px}.value{font-size:13px;font-weight:600}'
        '.title{font-size:20px;font-weight:600}</style>',
        f'<text x="100" y="32" class="title">Project 1 parser stages, {data["label"]}</text>',
        f'<text x="20" y="{top + plot_height / 2}" class="label" transform="rotate(-90 20 {top + plot_height / 2})">median latency (ns)</text>',
        f'<text x="{left + plot_width / 2}" y="{height - 24}" class="label" text-anchor="middle">stage</text>',
    ]
    for tick in range(5):
        value = maximum * tick / 4
        y = top + plot_height - plot_height * tick / 4
        parts.append(f'<line x1="{left}" y1="{y:.1f}" x2="{left + plot_width}" y2="{y:.1f}" class="grid"/>')
        parts.append(f'<text x="{left - 12}" y="{y + 5:.1f}" class="label" text-anchor="end">{value:.0f}</text>')
    parts.append(f'<line x1="{left}" y1="{top}" x2="{left}" y2="{top + plot_height}" class="axis"/>')
    parts.append(f'<line x1="{left}" y1="{top + plot_height}" x2="{left + plot_width}" y2="{top + plot_height}" class="axis"/>')
    for index, sample in enumerate(samples):
        center = left + plot_width * (index + 0.5) / len(samples)
        bar_height = plot_height * sample["median_ns"] / maximum
        x = center - bar_width / 2
        y = top + plot_height - bar_height
        parts.append(f'<rect x="{x:.1f}" y="{y:.1f}" width="{bar_width:.1f}" height="{bar_height:.1f}" class="bar"/>')
        parts.append(f'<text x="{center:.1f}" y="{y - 8:.1f}" class="value" text-anchor="middle">{sample["median_ns"]:.0f}</text>')
        parts.append(f'<text x="{center:.1f}" y="{top + plot_height + 26}" class="label" text-anchor="middle">{sample["name"].replace("_", " ")}</text>')
    parts.append('</svg>')
    pathlib.Path(sys.argv[2]).write_text("\n".join(parts) + "\n")


if __name__ == "__main__":
    main()
