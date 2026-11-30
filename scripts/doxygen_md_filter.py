#!/usr/bin/env python3

import os
import re
import sys

REPO_URL = "https://github.com/Bigfoot71/r3d/blob/master"

HEADING_RE = re.compile(r"^(#{1,6})\s+(.*?)\s*$")
FENCE_RE = re.compile(r"^\s*(```|~~~)")
ANCHOR_LINK_RE = re.compile(r"\]\(#([^)\s]+)\)")
RELATIVE_LINK_RE = re.compile(r"\]\((?!https?:|mailto:|#|/)([^)\s]+)\)")

def github_slug(text):
    text = text.replace("`", "").strip().lower()
    text = re.sub(r"[^\w\- ]", "", text)
    return text.replace(" ", "-")

def main():
    path = sys.argv[1]

    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()

    prefix = os.path.splitext(os.path.basename(path))[0].lower().replace("_", "-")

    out = []
    used = {}
    in_fence = False
    title_seen = False

    for line in lines:
        if FENCE_RE.match(line):
            in_fence = not in_fence
            out.append(line)
            continue

        if in_fence:
            out.append(line)
            continue

        m = HEADING_RE.match(line)
        if m and not title_seen:
            title_seen = True
        elif m and "{#" not in line:
            slug = github_slug(m.group(2))
            count = used.get(slug, 0)
            used[slug] = count + 1
            if count > 0:
                slug = f"{slug}-{count}"
            line = f"{line} {{#{prefix}-{slug}}}"

        line = ANCHOR_LINK_RE.sub(lambda l: f"](#{prefix}-{l.group(1)})", line)

        line = RELATIVE_LINK_RE.sub(
            lambda l: l.group(0) if l.group(1).endswith(".md") else f"]({REPO_URL}/{l.group(1)})",
            line,
        )

        out.append(line)

    sys.stdout.write("\n".join(out) + "\n")

if __name__ == "__main__":
    main()
