"""Advanced Numerical ロードマップ AN03 / AC01〜AC07: GMRES・Advanced Candidates と陰的輸送演算子の include 依存と MSBuild 登録を監査する。

確認すること（AN00 Baseline §1・§6・§7）:
1. Raven/Math 配下のファイルは Raven/Physics を include しない（Math は Physics に依存しない既存方針）。
2. Math に追加した解法・前処理（GmresSolver、BiCGStabSolver など NEW_FILES の Math 側）の .h / .inl は、
   標準ライブラリと Raven/Math だけを include する。
3. ImplicitGridTransportOperator.h / .cpp は、標準ライブラリ、Raven/Math、Raven/Physics/Numerical だけを include する
   （Physics -> Math の一方向）。
4. 新規ファイルが所有プロジェクトの Items.props / vcxproj.filters に登録され、structure.txt に載っている。
   .inl は対応する .h の末尾から include されている。
5. （--cxx を指定した場合）新規の公開ヘッダーが単独でコンパイルできる（-fsyntax-only）。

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
PHYSICS_DIR = "Raven/Physics/"
# 新規ファイル、所有プロジェクト、include を許す接頭辞です。
NEW_FILES = {
    "Raven/Math/Numerical/LinearAlgebra/ArnoldiEigenSolver.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/ArnoldiEigenSolver.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/GmresSolver.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/KrylovEigenSupport.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/KrylovEigenSupport.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/KrylovLeastSquares.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/KrylovLeastSquares.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/LanczosEigenSolver.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/LanczosEigenSolver.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/MinresSolver.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/MinresSolver.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.h": ("Foundation", (MATH_DIR,)),
    "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.inl": ("Foundation", (MATH_DIR,)),
    "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h": ("Runtime", (MATH_DIR, "Raven/Physics/Numerical/")),
    "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.cpp": ("Runtime", (MATH_DIR, "Raven/Physics/Numerical/")),
}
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

    # 1. Math -> Physics の include がないこと。
    math_files = [path for path in (source_root / MATH_DIR).rglob("*") if path.is_file() and path.suffix in SOURCE_SUFFIXES]
    for path in math_files:
        for kind, header in read_includes(path):
            if kind == "quote" and header.startswith(PHYSICS_DIR):
                violations.append(f"{relative_name(repo, path)}: Math から Physics を include しています: {header}")

    # 2・3. 新規ファイルの include。
    standard_headers = set()
    for name, (_, allowed) in sorted(NEW_FILES.items()):
        path = source_root / name
        if path.is_file() == False:
            violations.append(f"{name}: ファイルがありません")
            continue
        for kind, header in read_includes(path):
            if kind == "angle":
                standard_headers.add(header)
            elif header.startswith(allowed) == False:
                violations.append(f"{name}: 許可されていない include です: {header}")
            elif (source_root / header).is_file() == False:
                violations.append(f"{name}: 存在しないファイルを include しています: {header}")

    # 4. 登録と .h / .inl の対応。
    projects = {
        "Foundation": (msbuild_items(source_root / "Raven.Foundation.Items.props"), msbuild_items(source_root / "Raven.Foundation.vcxproj.filters")),
        "Runtime": (msbuild_items(source_root / "Raven.Runtime.Items.props"), msbuild_items(source_root / "Raven.Runtime.vcxproj.filters")),
    }
    structure = (repo / "structure.txt").read_text(encoding="utf-8-sig")
    structure_names = {line.strip(" |+-\\").strip() for line in structure.splitlines()}
    for name, (project, _) in sorted(NEW_FILES.items()):
        props, filters = projects[project]
        if name not in props:
            violations.append(f"{name}: Raven.{project}.Items.props に未登録です")
        if name not in filters:
            violations.append(f"{name}: Raven.{project}.vcxproj.filters に未登録です")
        if PurePosixPath(name).name not in structure_names:
            violations.append(f"{name}: structure.txt にありません")
        if name.endswith(".inl"):
            header = source_root / (name[:-4] + ".h")
            if header.is_file() == False or ("quote", name) not in read_includes(header):
                violations.append(f"{name}: 対応する .h から include されていません")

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

    print(f"Math files checked for Physics includes: {len(math_files)}")
    print(f"New files: {len(NEW_FILES)}")
    print(f"Standard headers used by new files: {', '.join(sorted(standard_headers))}")
    if arguments.cxx is not None:
        print(f"Standalone header compile ({arguments.cxx}): {compiled}/{len(headers)} succeeded")
    for violation in violations:
        print(f"VIOLATION: {violation}")
    print("Advanced Numerical include audit: " + ("FAILED" if violations else "passed"))
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
