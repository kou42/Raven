"""同じ計算をGLSLとHLSLで書いたShaderの、片方だけの変更を検出する。

確認済みの組のハッシュをgpu-shader-pairs.jsonに記録し、現在のソースと比べる。コメントと空白の違いは無視する。
計算が一致するかどうかは、このスクリプトでは分からない。両方を変えた後、OpenGL / Vulkan / DirectX 12の
比較テスト（scripts/test-physics-standalone.py --gpu ...）に合格してから、--recordで記録を更新する。
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

# Root/Root/Raven/Assets/Shaders 相対、拡張子なし。standaloneのGPU計算が両方の言語で持つShader。
PAIRS = (
    "Compute/AMRDiffusion1D",
    "Compute/GridPoisson",
    "Compute/Reduction",
    "DenseSDF",
    "GPUGridFluid",
    "GPUSPH",
    "SparseSDF",
)
LANGUAGES = ("comp", "hlsl")


def hash_source(path):
    text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", path.read_text(encoding="utf-8"), flags=re.DOTALL)
    # Preprocessorの行は改行に意味があるため、行の区切りは残す。
    lines = (" ".join(line.split()) for line in text.splitlines())
    return hashlib.sha256("\n".join(line for line in lines if line).encode("utf-8")).hexdigest()


def find_errors(recorded, current):
    errors = []
    for name in sorted(set(recorded) | set(current)):
        before = recorded.get(name, {})
        after = current.get(name, {})
        changed = [language for language in LANGUAGES if before.get(language) != after.get(language)]
        if len(changed) == 1:
            other = next(language for language in LANGUAGES if language not in changed)
            errors.append(f"{name}.{changed[0]} changed but {name}.{other} did not: apply the same change to both files")
        elif changed:
            errors.append(f"{name}: both files changed: run the GPU comparison tests, then record them with --record")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--record", action="store_true", help="Record the current sources after the comparison tests passed")
    parser.add_argument("--allow-one-sided", action="store_true",
                        help="With --record, accept a change that the other language does not need")
    options = parser.parse_args()
    if options.allow_one_sided and not options.record:
        parser.error("--allow-one-sided needs --record")
    record_path = options.root / "scripts/gpu-shader-pairs.json"
    shaders = options.root / "Root/Root/Raven/Assets/Shaders"
    current = {name: {language: hash_source(shaders / f"{name}.{language}") for language in LANGUAGES} for name in PAIRS}
    recorded = json.loads(record_path.read_text(encoding="utf-8")) if record_path.is_file() else {}
    errors = find_errors(recorded, current)
    if options.record:
        errors = [] if options.allow_one_sided else [error for error in errors if "did not" in error]
    if errors:
        raise ValueError("\n".join(errors))
    if options.record:
        record_path.write_text(json.dumps(current, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"GPU shader pairs PASS: {len(current)} pairs", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
