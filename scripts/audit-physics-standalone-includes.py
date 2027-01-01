"""PHS00: Physics の静的 include 閉包と MSBuild ソース登録を調査する。

実際のプリプロセッサ・リンカーではないため、条件分岐の両側を数える。
レポートは既存依存の基準であり、禁止依存が見つかるだけでは失敗にしない。
解決不能な Raven include や製品 .cpp の登録漏れ・重複は終了コード 1。
"""
import argparse
from collections import Counter, defaultdict, deque
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

CODE_SUFFIXES = {".h", ".hpp", ".hxx", ".inl", ".inc", ".cpp", ".c"}
INCLUDE = re.compile(r'^\s*#\s*include\s*(?:[<"]([^>"]+)[>"]|([^\n]+))', re.M)
BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.S)


def relative(path, root):
    return path.relative_to(root).as_posix()


def category(path):
    parts = path.split("/")
    if parts[:3] == ["Root", "Root", "Raven"] and len(parts) > 3:
        return parts[3]
    return "ThirdParty" if path.startswith("Root/Root/include/") else "Other"


def kind(path):
    parts = path.split("/")
    if "Tests" in parts:
        return "test"
    if "Debug" in parts:
        return "debug"
    return "production"


def includes(root, source):
    """引用符/山括弧の literal を解決。未解決の外部ヘッダー名も保持する。"""
    text = (root / source).read_text(encoding="utf-8-sig")
    text = BLOCK_COMMENT.sub("", text).replace("\\\n", "")
    for literal, macro in INCLUDE.findall(text):
        if not literal:
            yield None, "macro:" + macro.strip()
            continue
        name = literal.replace("\\", "/")
        for candidate in (
            (root / source).parent / name,
            root / "Root/Root" / name,
            root / "Root/Root/include" / name,
            root / name,
        ):
            candidate = candidate.resolve()
            if candidate.is_relative_to(root) and candidate.is_file():
                yield relative(candidate, root), None
                break
        else:
            yield None, name


def registration(root):
    """Items.props の literal 登録と .filters の表示登録。条件の評価はしない。"""
    owners = defaultdict(list)
    filters = defaultdict(list)
    for file in sorted((root / "Root/Root").glob("Raven.*.Items.props")):
        target = file.name.removesuffix(".Items.props")
        if target == "Raven.Root":
            target = "Root"
        for item in ET.parse(file).iter():
            value = item.get("Include", "").replace("\\", "/")
            if value.startswith("Raven/Physics/"):
                owners["Root/Root/" + value].append(target)
    for file in sorted((root / "Root/Root").glob("*.vcxproj.filters")):
        target = file.name.removesuffix(".vcxproj.filters")
        for item in ET.parse(file).iter():
            value = item.get("Include", "").replace("\\", "/")
            if value.startswith("Raven/Physics/"):
                filters["Root/Root/" + value].append(target)
    return owners, filters


def walk(root, roots):
    graph = {}
    unresolved = {}
    queue = deque(roots)
    while queue:
        path = queue.popleft()
        if path in graph:
            continue
        children = set()
        missing = set()
        for child, raw in includes(root, path):
            if child is None:
                missing.add(raw)
            elif Path(child).suffix.lower() in CODE_SUFFIXES:
                children.add(child)
        graph[path] = children
        unresolved[path] = sorted(missing)
        queue.extend(sorted(children - graph.keys()))
    return graph, unresolved


def closure(graph, root):
    seen = {root}
    queue = deque([root])
    while queue:
        node = queue.popleft()
        for child in graph[node] - seen:
            seen.add(child)
            queue.append(child)
    return seen - {root}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--json", type=Path, help="全ファイルの依存・所属を JSON で出力")
    args = parser.parse_args()
    root = args.root.resolve()
    physics = root / "Root/Root/Raven/Physics"
    if not physics.is_dir():
        parser.error("Physics directory not found")
    roots = sorted(relative(p, root) for p in physics.rglob("*")
                   if p.is_file() and p.suffix.lower() in CODE_SUFFIXES)
    graph, missing = walk(root, roots)
    owners, filters = registration(root)
    counts = defaultdict(Counter)
    direct = defaultdict(Counter)
    transitive = defaultdict(Counter)
    records = {}
    errors = []
    for path in roots:
        group = kind(path)
        extension = Path(path).suffix
        counts[group][extension] += 1
        direct_modules = {category(child) for child in graph[path]} - {"Physics"}
        reachable = closure(graph, path)
        modules = {category(child) for child in reachable} - {"Physics"}
        direct[group].update(direct_modules)
        transitive[group].update(modules)
        # .inl は翻訳単位ではない。ヘッダーは登録状況を記録のみ。
        if group == "production" and extension == ".cpp" and len(owners[path]) != 1:
            errors.append(f"production source owner: {path}: {owners[path]}")
        records[path] = {
            "kind": group,
            "direct": sorted(graph[path]),
            "transitive_modules": sorted(modules),
            "transitive_files": len(reachable),
            "owner": owners[path],
            "filters": filters[path],
        }
    for path, names in missing.items():
        for name in names:
            if name.startswith("Raven/"):
                errors.append(f"unresolved Raven include: {path}: {name}")
    summary = {
        "physics_code_files": len(roots),
        "reachable_repository_code_files": len(graph),
        "groups": {key: dict(sorted(value.items())) for key, value in sorted(counts.items())},
        "direct_modules": {key: dict(sorted(value.items())) for key, value in sorted(direct.items())},
        "transitive_modules": {key: dict(sorted(value.items())) for key, value in sorted(transitive.items())},
        "unresolved_raven_count": sum(name.startswith("Raven/") for names in missing.values() for name in names),
        "errors": errors,
    }
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    if args.json:
        args.json.write_text(json.dumps({"summary": summary, "files": records,
                                         "include_graph": {k: sorted(v) for k, v in sorted(graph.items())},
                                         "unresolved": {k: v for k, v in sorted(missing.items()) if v}},
                                        ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
