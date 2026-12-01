#!/usr/bin/env python3
"""Fast repository checks that need no SDK build. Run it before every push and pull request.

  1. Relative links and images in the public docs (and the package and VM docs) point at files that exist.
  2. AI-assistant files (.claude/, .agents/, AGENTS.md, CLAUDE.md, .cursor/ ...) are not committed.
  3. The public front page (root docs, .github/, README.sdk) names Raya, not the upstream project.

Usage: python3 tool/raya_repo_check.py   (exit code 0 = clean)
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

# Pages whose links must resolve: the front page and the user documentation.
LINK_CHECKED = [
    "README.md", "CONTRIBUTING.md", "SECURITY.md", "CODE_OF_CONDUCT.md", "CHANGELOG.md",
    "RAYA_PATCHES.md", "licenses/README.md", "docs/README.md", "docs/benchmarks.md",
    ".github/PULL_REQUEST_TEMPLATE.md", "build/README.dart.md", "tools/bots/README.md",
    "sdk/lib/html/doc/WORKAROUNDS.md", "sdk/lib/html/doc/NATIVE_NULL_ASSERTIONS.md",
]
LINK_CHECKED_DIRS = ["docs/raya", "runtime/docs"]
LINK_CHECKED_GLOBS = ["pkg/*/README.md"]

# Files on the public front page that must not name the upstream project.
BRANDED = [
    "README.md", "CONTRIBUTING.md", "SECURITY.md", "CODE_OF_CONDUCT.md", "CHANGELOG.md",
    "README.sdk", "licenses/README.md", "docs/README.md", "docs/benchmarks.md",
]
BRANDED_DIRS = [".github"]
# Paths, identifiers and URLs that legitimately contain the upstream name.
BRANDING_ALLOWED = re.compile(
    r"\]\([^)]*\)|runtime/tests/vm/dart/|coming-from-dart|dart-sdk|\bdart:[a-z_]|`[^`]*dart[^`]*`", re.I)
UPSTREAM_NAME = re.compile(r"\bdart\b", re.I)

AGENT_FILE = re.compile(
    r"(^|/)(\.agents?|\.claude|\.cursor|\.windsurf|\.aider[^/]*)(/|$)"
    r"|(^|/)(AGENTS|CLAUDE|GEMINI)\.md$|(^|/)\.cursorrules$")

LINK = re.compile(r"!?\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)|<(?:img|a)\s[^>]*(?:src|href)=\"([^\"]+)\"")


def tracked_files():
    out = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, check=True,
                         capture_output=True).stdout.decode()
    return [p for p in out.split("\0") if p]


def expand(files, dirs, suffixes):
    result = [f for f in files if os.path.exists(os.path.join(ROOT, f))]
    for d in dirs:
        for base, _, names in os.walk(os.path.join(ROOT, d)):
            for n in sorted(names):
                if n.endswith(suffixes):
                    result.append(os.path.relpath(os.path.join(base, n), ROOT))
    return result


def strip_code(text):
    """Drops fenced code blocks so sample code is not link-checked."""
    return re.sub(r"^```.*?^```", "", text, flags=re.S | re.M)


def check_links(errors):
    pages = expand(LINK_CHECKED, LINK_CHECKED_DIRS, (".md",))
    for g in LINK_CHECKED_GLOBS:
        pages += sorted(os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, g)))
    for page in pages:
        with open(os.path.join(ROOT, page), encoding="utf-8") as f:
            text = strip_code(f.read())
        for m in LINK.finditer(text):
            target = m.group(1) or m.group(2)
            if re.match(r"^[a-z][a-z0-9+.-]*:", target, re.I) or target.startswith("#"):
                continue
            path = target.split("#", 1)[0].split("?", 1)[0]
            if not path:
                continue
            resolved = os.path.normpath(os.path.join(ROOT, os.path.dirname(page), path))
            if not os.path.exists(resolved):
                errors.append(f"{page}: broken link to {target}")


def check_agent_files(errors, files):
    for f in files:
        if AGENT_FILE.search(f):
            errors.append(f"{f}: AI-assistant files are not committed (see .gitignore)")


def check_branding(errors):
    for page in expand(BRANDED, BRANDED_DIRS, (".md", ".yml", ".yaml")):
        with open(os.path.join(ROOT, page), encoding="utf-8") as f:
            for n, line in enumerate(f, 1):
                if UPSTREAM_NAME.search(BRANDING_ALLOWED.sub("", line)):
                    errors.append(f"{page}:{n}: names the upstream project: {line.strip()[:100]}")


def main():
    errors = []
    check_links(errors)
    check_agent_files(errors, tracked_files())
    check_branding(errors)
    for e in errors:
        print(e)
    print(f"raya_repo_check: {'FAILED, ' + str(len(errors)) + ' problem(s)' if errors else 'ok'}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
