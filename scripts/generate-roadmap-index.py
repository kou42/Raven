"""Regenerate the marked sections of roadmap/README.md."""
import argparse
from pathlib import Path
import sys

from roadmap_common import check


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--check", action="store_true", help="check without modifying files")
    args = parser.parse_args()
    try:
        original, generated, errors = check(args.root)
        if errors:
            print("\n".join(errors), file=sys.stderr)
            return 1
        if original != generated:
            if args.check:
                print("roadmap/README.md is stale; run scripts/generate-roadmap-index.py", file=sys.stderr)
                return 1
            (args.root / "roadmap/README.md").write_text(generated, encoding="utf-8", newline="\n")
        print("Roadmap index is up to date.")
        return 0
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
