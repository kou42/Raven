"""Validate roadmap metadata, inventory, current local links and generated README."""
import argparse
from pathlib import Path
import sys

from roadmap_common import check


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()
    try:
        original, generated, errors = check(args.root, validate_links=True)
        if original != generated:
            errors.append("roadmap/README.md is stale; run scripts/generate-roadmap-index.py")
        if errors:
            print("\n".join(errors), file=sys.stderr)
            return 1
        print("Roadmap validation passed (known legacy link exceptions retained).")
        return 0
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
