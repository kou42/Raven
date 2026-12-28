"""Graph Theory ロードマップ GT05: Graph 層の include 依存と MSBuild 登録を監査する。

確認すること（GT00 Baseline §1・§6、GT04 Implementation Record の依存の向き）:
1. Raven/Graph 配下のファイルは、標準ライブラリと Raven/Graph 自身だけを include する（Core を含む他モジュールへ依存しない）。
2. Raven/Graph を include する Graph 外のファイルは、個別に承認したglTFとJobsのファイルだけである。
   Graph 側から Gltf を include しないことは 1 で確認できるため、Gltf -> Graph の一方向になる。
3. Graph のファイルが Raven.Foundation.Items.props と Raven.Foundation.vcxproj.filters に、glTF が Raven.Runtime 側、Jobs が Raven.Foundation 側に
   登録され、structure.txt にファイル名が載っている。.inl は対応する .h の末尾から include されている。
4. （--cxx を指定した場合）Graph の各公開ヘッダーと利用側のヘッダーが単独でコンパイルできる（-fsyntax-only）。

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
GRAPH_DIR = "Raven/Graph/"
# Graph を include してよい Graph 外のファイル（所属プロジェクト別）です。
RUNTIME_CONSUMERS = {
    "Raven/Gltf/NodeHierarchyGraphView.h",
    "Raven/Gltf/NodeHierarchyGraphView.cpp",
}
# Jobs全体を許可せず、Graphを利用する構築境界だけを個別に登録する。
FOUNDATION_CONSUMERS = {
    "Raven/Core/Jobs/JobResult.h",
    "Raven/Core/Jobs/JobResult.inl",
    "Raven/Core/Jobs/JobTypes.h",
    "Raven/Core/Jobs/Graph/CompiledJobGraph.cpp",
    "Raven/Core/Jobs/Graph/CompiledJobGraph.h",
    "Raven/Core/Jobs/Graph/JobGraphBuilder.cpp",
    "Raven/Core/Jobs/Graph/JobGraphBuilder.h",
    "Raven/Core/Jobs/Graph/JobGraphBuilder.inl",
}
# 直接includeを許可するファイルと、間接利用で登録を検証するファイルを区別する。
DIRECT_CONSUMERS = {
    "Raven/Gltf/NodeHierarchyGraphView.h",
    "Raven/Core/Jobs/JobResult.h",
    "Raven/Core/Jobs/Graph/CompiledJobGraph.h",
    "Raven/Core/Jobs/Graph/JobGraphBuilder.cpp",
}
REGISTERED_CONSUMERS = RUNTIME_CONSUMERS | FOUNDATION_CONSUMERS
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

    all_sources = [path for path in (source_root / "Raven").rglob("*") if path.is_file() and path.suffix in SOURCE_SUFFIXES]
    graph_files = sorted(path for path in all_sources if relative_name(repo, path).startswith(GRAPH_DIR))
    if len(graph_files) == 0:
        violations.append("Raven/Graph にファイルがありません")

    # 1. Graph 内の include。
    standard_headers = set()
    for path in graph_files:
        name = relative_name(repo, path)
        for kind, header in read_includes(path):
            if kind == "angle":
                standard_headers.add(header)
            elif header.startswith(GRAPH_DIR) == False:
                violations.append(f"{name}: Graph 外を include しています: {header}")
            elif (source_root / header).is_file() == False:
                violations.append(f"{name}: 存在しないファイルを include しています: {header}")

    # 2. Graph を include する Graph 外のファイル。
    consumers = []
    for path in all_sources:
        name = relative_name(repo, path)
        if name.startswith(GRAPH_DIR):
            continue
        if any(kind == "quote" and header.startswith(GRAPH_DIR) for kind, header in read_includes(path)):
            consumers.append(name)
            if name not in DIRECT_CONSUMERS:
                violations.append(f"{name}: 許可リスト外のファイルが Graph を include しています")
    # 間接利用のファイルも登録を確認し、直接依存するファイルはincludeを必須とする。
    for name in sorted(REGISTERED_CONSUMERS):
        if (source_root / name).is_file() == False:
            violations.append(f"{name}: 承認済みファイルが見つかりません")
        elif name in DIRECT_CONSUMERS and name not in consumers:
            violations.append(f"{name}: 承認済みファイルが Graph を include していません")

    # 3. 登録と .h / .inl の対応。
    foundation_props = msbuild_items(source_root / "Raven.Foundation.Items.props")
    foundation_filters = msbuild_items(source_root / "Raven.Foundation.vcxproj.filters")
    runtime_props = msbuild_items(source_root / "Raven.Runtime.Items.props")
    runtime_filters = msbuild_items(source_root / "Raven.Runtime.vcxproj.filters")
    structure = (repo / "structure.txt").read_text(encoding="utf-8-sig")
    structure_names = {line.strip(" |+-\\").strip() for line in structure.splitlines()}
    registered_graph = {item for item in foundation_props if item.startswith(GRAPH_DIR)}
    foundation_files = graph_files + [source_root / name for name in sorted(FOUNDATION_CONSUMERS)]
    for path in foundation_files:
        name = relative_name(repo, path)
        if name in runtime_props or name in runtime_filters:
            violations.append(f"{name}: Runtimeに誤登録されています")
        if name not in foundation_props:
            violations.append(f"{name}: Raven.Foundation.Items.props に未登録です")
        if name not in foundation_filters:
            violations.append(f"{name}: Raven.Foundation.vcxproj.filters に未登録です")
        if path.name not in structure_names:
            violations.append(f"{name}: structure.txt にありません")
        if path.suffix == ".inl":
            header = path.with_suffix(".h")
            expected = relative_name(repo, path)
            if header.is_file() == False or ("quote", expected) not in read_includes(header):
                violations.append(f"{name}: 対応する .h から include されていません")
    for item in sorted(registered_graph - {relative_name(repo, path) for path in graph_files}):
        violations.append(f"{item}: props に登録されていますが、ファイルがありません")
    for name in sorted(RUNTIME_CONSUMERS):
        if name in foundation_props or name in foundation_filters:
            violations.append(f"{name}: Foundationに誤登録されています")
        if name not in runtime_props:
            violations.append(f"{name}: Raven.Runtime.Items.props に未登録です")
        if name not in runtime_filters:
            violations.append(f"{name}: Raven.Runtime.vcxproj.filters に未登録です")
        if PurePosixPath(name).name not in structure_names:
            violations.append(f"{name}: structure.txt にありません")

    # 4. ヘッダー単独コンパイル。
    headers = [relative_name(repo, path) for path in graph_files if path.suffix == ".h"]
    headers += sorted(name for name in REGISTERED_CONSUMERS if name.endswith(".h"))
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

    print(f"Graph files: {len(graph_files)} ({sum(1 for path in graph_files if path.suffix == '.h')} headers)")
    print(f"Standard headers used by Graph: {', '.join(sorted(standard_headers))}")
    print(f"Files outside Graph that include Graph: {', '.join(sorted(consumers)) if consumers else '(none)'}")
    if arguments.cxx is not None:
        print(f"Standalone header compile ({arguments.cxx}): {compiled}/{len(headers)} succeeded")
    for violation in violations:
        print(f"VIOLATION: {violation}")
    print("Graph include audit: " + ("FAILED" if violations else "passed"))
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
