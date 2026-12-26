"""Continuum ロードマップ CM05: Phase 5 で Physics/Continuum に追加したファイルの include 依存と MSBuild 登録を監査する。

確認すること（CM00 Baseline §2、§11、Continuum Roadmap §2）:
1. Raven/Math 配下のファイルは Raven/Geometry と Raven/Physics を include しない（Math は Geometry・Physics に依存しない既存方針）。
   Continuum が include する Math ヘッダーを経由して、Geometry や Physics の他モジュールへ間接的に依存しないことの確認を兼ねます。
2. Physics/Continuum のファイル（NEW_FILES）は、標準ライブラリ、Raven/Math、Raven/Physics/Continuum だけを include する
   （Geometry、Physics の他モジュール、Runtime 系に依存しない）。
   例外として、PSI08 の独立診断（CONSERVATION_USERS）だけは Raven/Physics/Conservation を include できる
   （ソルバー側から Conservation へは依存しない）。
3. 新規ファイルが Raven.Runtime.Items.props / Raven.Runtime.vcxproj.filters に登録され、structure.txt に載っている。
   Raven/Physics/Continuum 配下に NEW_FILES 以外のファイルがない。
4. Physics/Continuum を include している Root/Root/Raven 配下のファイル（利用点）を一覧にする（違反ではなく記録）。
5. （--cxx を指定した場合）公開ヘッダーが単独でコンパイルできる（-fsyntax-only）。

audit-dec-includes.py と同じ手順で、対象を Phase 5 のものにしています。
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
PHYSICS_DIR = "Raven/Physics/"
CONTINUUM_DIR = "Raven/Physics/Continuum/"
CONSERVATION_DIR = "Raven/Physics/Conservation/"
ALLOWED = (MATH_DIR, CONTINUUM_DIR)
# PSI08: 診断の結果を共通の Snapshot に変えるため、この 2 ファイルだけに Conservation の include を許可します。
CONSERVATION_USERS = {
    "Raven/Physics/Continuum/ContinuumConservation.cpp",
    "Raven/Physics/Continuum/ContinuumConservation.h",
}
NEW_FILES = [
    "Raven/Physics/Continuum/AveragedNodalPressure.cpp",
    "Raven/Physics/Continuum/AveragedNodalPressure.h",
    "Raven/Physics/Continuum/ContinuumConservation.cpp",
    "Raven/Physics/Continuum/ContinuumConservation.h",
    "Raven/Physics/Continuum/ContinuumDynamicsParticipant.cpp",
    "Raven/Physics/Continuum/ContinuumDynamicsParticipant.h",
    "Raven/Physics/Continuum/ContinuumTypes.cpp",
    "Raven/Physics/Continuum/ContinuumTypes.h",
    "Raven/Physics/Continuum/ContinuumTypes.inl",
    "Raven/Physics/Continuum/ContinuumWorld.cpp",
    "Raven/Physics/Continuum/ContinuumWorld.h",
    "Raven/Physics/Continuum/HyperelasticStatic.cpp",
    "Raven/Physics/Continuum/HyperelasticStatic.h",
    "Raven/Physics/Continuum/HyperelasticTetElement.cpp",
    "Raven/Physics/Continuum/HyperelasticTetElement.h",
    "Raven/Physics/Continuum/LinearElasticAssembly.cpp",
    "Raven/Physics/Continuum/LinearElasticAssembly.h",
    "Raven/Physics/Continuum/LinearElasticDynamics.cpp",
    "Raven/Physics/Continuum/LinearElasticDynamics.h",
    "Raven/Physics/Continuum/LinearElasticMaterial.cpp",
    "Raven/Physics/Continuum/LinearElasticMaterial.h",
    "Raven/Physics/Continuum/LinearElasticMatrixFree.cpp",
    "Raven/Physics/Continuum/LinearElasticMatrixFree.h",
    "Raven/Physics/Continuum/LinearElasticStatic.cpp",
    "Raven/Physics/Continuum/LinearElasticStatic.h",
    "Raven/Physics/Continuum/LinearTetElement.cpp",
    "Raven/Physics/Continuum/LinearTetElement.h",
    "Raven/Physics/Continuum/NeoHookeanMaterial.cpp",
    "Raven/Physics/Continuum/NeoHookeanMaterial.h",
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

    # 1. Math -> Geometry / Physics の include がないこと。
    math_files = [path for path in (source_root / MATH_DIR).rglob("*") if path.is_file() and path.suffix in SOURCE_SUFFIXES]
    for path in math_files:
        for kind, header in read_includes(path):
            if kind == "quote" and header.startswith((GEOMETRY_DIR, PHYSICS_DIR)):
                violations.append(f"{relative_name(repo, path)}: Math から Geometry / Physics を include しています: {header}")

    # 2. 新規ファイルの include。
    standard_headers = set()
    for name in NEW_FILES:
        path = source_root / name
        if path.is_file() == False:
            violations.append(f"{name}: ファイルがありません")
            continue
        allowed = ALLOWED + (CONSERVATION_DIR,) if name in CONSERVATION_USERS else ALLOWED
        for kind, header in read_includes(path):
            if kind == "angle":
                standard_headers.add(header)
            elif header.startswith(allowed) == False:
                violations.append(f"{name}: 許可されていない include です: {header}")
            elif (source_root / header).is_file() == False:
                violations.append(f"{name}: 存在しないファイルを include しています: {header}")

    # 3. 登録と structure.txt。.cpp・.h は props と filters の両方、.inl は filters の None 項目と props の RavenRuntimeInline に載る。
    props = msbuild_items(source_root / "Raven.Runtime.Items.props")
    filters = msbuild_items(source_root / "Raven.Runtime.vcxproj.filters")
    structure = (repo / "structure.txt").read_text(encoding="utf-8-sig")
    structure_names = {line.strip(" |+-\\").strip() for line in structure.splitlines()}
    for name in NEW_FILES:
        if name not in props:
            violations.append(f"{name}: Raven.Runtime.Items.props に未登録です")
        if name not in filters:
            violations.append(f"{name}: Raven.Runtime.vcxproj.filters に未登録です")
        if PurePosixPath(name).name not in structure_names:
            violations.append(f"{name}: structure.txt にありません")
    actual = sorted(relative_name(repo, path) for path in (source_root / CONTINUUM_DIR).rglob("*") if path.is_file())
    for name in actual:
        if name not in NEW_FILES:
            violations.append(f"{name}: NEW_FILES にない Physics/Continuum のファイルです")

    # 4. 利用点（Physics/Continuum の外から Physics/Continuum を include するファイル）。
    users = []
    for path in (source_root / "Raven").rglob("*"):
        if path.is_file() and path.suffix in SOURCE_SUFFIXES and relative_name(repo, path).startswith(CONTINUUM_DIR) == False:
            if any(kind == "quote" and header.startswith(CONTINUUM_DIR) for kind, header in read_includes(path)):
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

    print(f"Math files checked for Geometry / Physics includes: {len(math_files)}")
    print(f"New files: {len(NEW_FILES)}")
    print(f"Standard headers used by new files: {', '.join(sorted(standard_headers))}")
    print(f"Files outside Physics/Continuum that include Physics/Continuum: {', '.join(users) if users else 'none'}")
    if arguments.cxx is not None:
        print(f"Standalone header compile ({arguments.cxx}): {compiled}/{len(headers)} succeeded")
    for violation in violations:
        print(f"VIOLATION: {violation}")
    print("Continuum include audit: " + ("FAILED" if violations else "passed"))
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
