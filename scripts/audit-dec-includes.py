"""DEC ロードマップ DE04: Phase 4 で Geometry/DEC に追加したファイルの include 依存と MSBuild 登録を監査する。

確認すること（DE00 Baseline §1、DEC Roadmap §2）:
1. Raven/Math 配下のファイルは Raven/Geometry を include しない（Math は Geometry に依存しない既存方針）。
2. Geometry/DEC のファイル（NEW_FILES）は、標準ライブラリ、Raven/Math、Raven/Geometry の Core・Topology・DEC（DA06 以降は Tetrahedral/Tetrahedral3D.h も）だけを include する
   （Physics・Runtime 系・Raven/Graph には依存しない）。
3. 新規ファイルが Raven.Foundation.Items.props / vcxproj.filters に登録され、structure.txt に載っている。
   Raven/Geometry/DEC 配下に NEW_FILES 以外のファイルがない。
4. Geometry/DEC を include している Root/Root/Raven 配下のファイル（利用点）を一覧にする（違反ではなく記録）。
5. （--cxx を指定した場合）新規の公開ヘッダーが単独でコンパイルできる（-fsyntax-only）。

audit-large-scale-optimization-includes.py と同じ手順で、対象を Phase 4 のものにしています。
作業ツリーのファイルを読みます。終了コードは違反があれば 1、なければ 0 です。
"""

import argparse
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


SOURCE_ROOT = Path("Root/Root")
MATH_DIR = "Raven/Math/"
GEOMETRY_DIR = "Raven/Geometry/"
DEC_DIR = "Raven/Geometry/DEC/"
# DA06: DecComplex3D は TetMesh（Tetrahedral3D.h）を入力に取るため、このヘッダーだけを追加で許可します（ディレクトリ全体ではありません）。
ALLOWED = (MATH_DIR, "Raven/Geometry/Core/", "Raven/Geometry/Topology/", DEC_DIR, "Raven/Geometry/Tetrahedral/Tetrahedral3D.h")
NEW_FILES = [
    "Raven/Geometry/DEC/DecComplex.cpp",
    "Raven/Geometry/DEC/DecComplex.h",
    "Raven/Geometry/DEC/DecComplex3D.cpp",
    "Raven/Geometry/DEC/DecComplex3D.h",
    "Raven/Geometry/DEC/DecHodgeDecomposition.cpp",
    "Raven/Geometry/DEC/DecHodgeDecomposition.h",
    "Raven/Geometry/DEC/DecHodgeLaplacian.cpp",
    "Raven/Geometry/DEC/DecHodgeLaplacian.h",
    "Raven/Geometry/DEC/DecHodgeStar.cpp",
    "Raven/Geometry/DEC/DecHodgeStar.h",
    "Raven/Geometry/DEC/DecHodgeStar3D.cpp",
    "Raven/Geometry/DEC/DecHodgeStar3D.h",
    "Raven/Geometry/DEC/DecPoisson.cpp",
    "Raven/Geometry/DEC/DecPoisson.h",
    "Raven/Geometry/DEC/DecWhitneyMass.cpp",
    "Raven/Geometry/DEC/DecWhitneyMass.h",
]
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".h", ".hpp", ".inl", ".ixx"}
INCLUDE = re.compile(r'^\s*#\s*include\s*(?:"([^"]+)"|<([^>]+)>)')
COMMENTS = re.compile(r"/\*[\s\S]*?\*/|//[^\n]*")
MSBUILD_NAMESPACE = "{http://schemas.microsoft.com/developer/msbuild/2003}"


def read_includes(path):
    # コメント内の #include を数えないよう、コメントを除いてから行ごとに読みます。
    text = COMMENTS.sub("", path.read_text(encoding="utf-8-sig"))
    includes = []
    for line in text.splitlines():
        match = INCLUDE.match(line)
        if match is not None:
            if match.group(1) is not None:
                includes.append(("quote", match.group(1)))
            else:
                includes.append(("angle", match.group(2)))
    return includes


def relative_name(repo, path):
    return PurePosixPath(path.relative_to(repo / SOURCE_ROOT)).as_posix()


def msbuild_items(path):
    # props / filters の Include 属性を、Root/Root 基準の / 区切りパスとして集めます。
    items = set()
    for element in ET.parse(path).getroot().iter():
        include = element.get("Include")
        if include is not None and element.tag.startswith(MSBUILD_NAMESPACE) and element.tag != MSBUILD_NAMESPACE + "Filter":
            items.add(include.replace("\\", "/"))
    return items


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--repo", default=str(Path(__file__).resolve().parent.parent))
    parser.add_argument("--cxx", help="ヘッダー単独コンパイルに使うコンパイラ（例: g++、clang++）。省略時は実行しません。")
    arguments = parser.parse_args()
    repo = Path(arguments.repo).resolve()
    source_root = repo / SOURCE_ROOT
    violations = []

    # 1. Math -> Geometry の include がないこと。
    math_files = [path for path in (source_root / MATH_DIR).rglob("*") if path.is_file() and path.suffix in SOURCE_SUFFIXES]
    for path in math_files:
        for kind, header in read_includes(path):
            if kind == "quote" and header.startswith(GEOMETRY_DIR):
                violations.append(f"{relative_name(repo, path)}: Math から Geometry を include しています: {header}")

    # 2. 新規ファイルの include。
    standard_headers = set()
    for name in NEW_FILES:
        path = source_root / name
        if path.is_file() == False:
            violations.append(f"{name}: ファイルがありません")
            continue
        for kind, header in read_includes(path):
            if kind == "angle":
                standard_headers.add(header)
            elif header.startswith(ALLOWED) == False:
                violations.append(f"{name}: 許可されていない include です: {header}")
            elif (source_root / header).is_file() == False:
                violations.append(f"{name}: 存在しないファイルを include しています: {header}")

    # 3. 登録と structure.txt。
    props = msbuild_items(source_root / "Raven.Foundation.Items.props")
    filters = msbuild_items(source_root / "Raven.Foundation.vcxproj.filters")
    structure = (repo / "structure.txt").read_text(encoding="utf-8-sig")
    structure_names = {line.strip(" |+-\\").strip() for line in structure.splitlines()}
    for name in NEW_FILES:
        if name not in props:
            violations.append(f"{name}: Raven.Foundation.Items.props に未登録です")
        if name not in filters:
            violations.append(f"{name}: Raven.Foundation.vcxproj.filters に未登録です")
        if PurePosixPath(name).name not in structure_names:
            violations.append(f"{name}: structure.txt にありません")
    actual = sorted(relative_name(repo, path) for path in (source_root / DEC_DIR).rglob("*") if path.is_file())
    for name in actual:
        if name not in NEW_FILES:
            violations.append(f"{name}: NEW_FILES にない Geometry/DEC のファイルです")

    # 4. 利用点（Geometry/DEC の外から Geometry/DEC を include するファイル）。
    users = []
    for path in (source_root / "Raven").rglob("*"):
        if path.is_file() and path.suffix in SOURCE_SUFFIXES and relative_name(repo, path).startswith(DEC_DIR) == False:
            if any(kind == "quote" and header.startswith(DEC_DIR) for kind, header in read_includes(path)):
                users.append(relative_name(repo, path))

    # 5. ヘッダー単独コンパイル。
    headers = sorted(name for name in NEW_FILES if name.endswith(".h"))
    compiled = 0
    if arguments.cxx is not None:
        with tempfile.TemporaryDirectory() as directory:
            for header in headers:
                unit = Path(directory) / "unit.cpp"
                unit.write_text(f'#include "{header}"\n', encoding="utf-8")
                command = [arguments.cxx, "-std=c++23", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-fsyntax-only",
                           f"-I{source_root}", str(unit)]
                completed = subprocess.run(command, capture_output=True, text=True)
                if completed.returncode != 0:
                    violations.append(f"{header}: 単独コンパイルに失敗しました\n{completed.stderr[:2000]}")
                else:
                    compiled += 1

    print(f"Math files checked for Geometry includes: {len(math_files)}")
    print(f"New files: {len(NEW_FILES)}")
    print(f"Standard headers used by new files: {', '.join(sorted(standard_headers))}")
    print(f"Files outside Geometry/DEC that include Geometry/DEC: {', '.join(users) if users else 'none'}")
    if arguments.cxx is not None:
        print(f"Standalone header compile ({arguments.cxx}): {compiled}/{len(headers)} succeeded")
    for violation in violations:
        print(f"VIOLATION: {violation}")
    print("DEC include audit: " + ("FAILED" if violations else "passed"))
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
