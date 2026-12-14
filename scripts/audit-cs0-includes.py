"""CSV06 の固定 Git tree から C/C++ の include と MSBuild の登録を監査する。"""

import argparse
from collections import Counter, defaultdict, deque
import json
from pathlib import Path, PurePosixPath
import posixpath
import re
import subprocess
import xml.etree.ElementTree as ET


PROJECT_ROOT = "Root/Root"
SOURCE_ROOT = PROJECT_ROOT + "/Raven/"
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".h", ".hpp", ".inl", ".ixx"}
DIRECTIVE = re.compile(r"^\s*#\s*(include|ifdef|ifndef|if|elif|else|endif)\b(.*)")
INCLUDE = re.compile(r'(?:"([^"]+)"|<([^>]+)>)\s*$')
COMMENTS_AND_LITERALS = re.compile(
    r'/\*[\s\S]*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
)


def git(repo, *args):
    return subprocess.check_output(("git", "-C", str(repo), *args))


def tree_blobs(repo, revision):
    entries = {}
    for record in git(repo, "ls-tree", "-r", "-z", revision).split(b"\0"):
        if not record:
            continue
        info, name = record.split(b"\t", 1)
        _, kind, oid = info.split()
        if kind == b"blob":
            entries[name.decode("utf-8")] = oid
    return entries


def read_blobs(repo, entries, selected):
    # ファイルを1件ずつ固定の blob ID で取得し、作業ツリーや未追跡ファイルを読まない。
    blobs = {}
    with subprocess.Popen(
        ("git", "-C", str(repo), "cat-file", "--batch"),
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
    ) as process:
        for path in sorted(selected):
            process.stdin.write(entries[path] + b"\n")
            process.stdin.flush()
            header = process.stdout.readline().split()
            if len(header) != 3 or header[1] != b"blob":
                raise RuntimeError(f"Unable to read tracked blob: {path}")
            size = int(header[2])
            payload = process.stdout.read(size)
            if len(payload) != size or process.stdout.read(1) != b"\n":
                raise RuntimeError(f"Incomplete tracked blob: {path}")
            blobs[path] = payload.decode("utf-8-sig")
        process.stdin.close()
        if process.wait() != 0:
            raise RuntimeError("git cat-file failed")
    return blobs


def without_comments(text):
    def replace(match):
        token = match[0]
        if token.startswith(("//", "/*")):
            return re.sub(r"[^\n]", " ", token)
        return token

    return COMMENTS_AND_LITERALS.sub(replace, text)


def logical_lines(text):
    line = ""
    first = 1
    for number, physical in enumerate(text.splitlines(), 1):
        if not line:
            first = number
        if physical.endswith("\\"):
            line += physical[:-1]
        else:
            yield first, line + physical
            line = ""


def includes(text):
    stack = []
    logical = list(logical_lines(text))
    if not logical:
        return
    tokens = without_comments("\n".join(token for _, token in logical)).split("\n")
    for (line, _), token in zip(logical, tokens, strict=True):
        match = DIRECTIVE.match(token)
        if match is None:
            continue
        directive, body = match.groups()
        body = body.strip()
        if directive in {"if", "ifdef", "ifndef"}:
            stack.append([f"#{directive} {body}"])
        elif directive in {"elif", "else"} and stack:
            stack[-1].append(f"#{directive} {body}".rstrip())
        elif directive == "endif" and stack:
            stack.pop()
        elif directive == "include":
            literal = INCLUDE.fullmatch(body)
            conditions = tuple(" / ".join(branch) for branch in stack)
            if literal is None:
                yield line, body, "macro", conditions
            elif literal[1] is not None:
                yield line, literal[1], "quoted", conditions
            else:
                yield line, literal[2], "angle", conditions


def resolve_include(path, name, kind, tracked):
    roots = [PROJECT_ROOT + "/include", PROJECT_ROOT]
    if kind == "quoted":
        roots.insert(0, posixpath.dirname(path))
    for root in roots:
        candidate = posixpath.normpath(posixpath.join(root, name.replace("\\", "/")))
        if candidate.casefold() in tracked:
            return tracked[candidate.casefold()]
    return None


def category(kind, name, target, sources):
    if target in sources:
        return "Raven 内部"
    if target is not None:
        return "追跡済みスコープ外"
    if kind == "macro":
        return "マクロ指定"
    if "generated" in name.casefold():
        return "生成物候補（未解決）"
    if kind == "angle":
        return "標準・外部候補（未解決）"
    return "引用形式（未解決）"


def xml_nodes(element, conditions=()):
    condition = element.get("Condition")
    if condition:
        conditions += (condition,)
    yield element.tag.rsplit("}", 1)[-1], element, conditions
    for child in element:
        yield from xml_nodes(child, conditions)


def project_metadata(project_files):
    projects = {}
    owners = defaultdict(set)
    registrations = []
    unresolved = []
    for path, text in sorted(project_files.items()):
        if not path.endswith(".vcxproj"):
            continue
        project = PurePosixPath(path).stem
        projects[project] = []
        documents = [(path, tuple(xml_nodes(ET.fromstring(text))), ())]
        for tag, item, conditions in documents[0][1]:
            value = item.get("Project", "").replace("\\", "/")
            imported = posixpath.normpath(posixpath.join(PROJECT_ROOT, value))
            if tag == "Import" and imported in project_files:
                documents.append((imported, tuple(xml_nodes(ET.fromstring(project_files[imported]))), conditions))

        for metadata, nodes, inherited in documents:
            for tag, item, conditions in nodes:
                raw = item.get("Include", "")
                value = raw.replace("\\", "/")
                conditions = inherited + conditions
                if tag == "ProjectReference" and value:
                    projects[project].append({"to": PurePosixPath(value).stem, "conditions": conditions})
                    continue
                if not value or (tag not in {"ClCompile", "ClInclude", "None"} and not tag.startswith("Raven")):
                    continue
                if value.startswith("Raven/"):
                    path = posixpath.normpath(posixpath.join(PROJECT_ROOT, value))
                    if PurePosixPath(path).suffix in SOURCE_SUFFIXES:
                        owners[path].add(project)
                        registrations.append({
                            "project": project, "file": path, "metadata": metadata,
                            "item": tag, "conditions": conditions,
                        })
                elif value.startswith("@("):
                    # 実ファイルは上で import 先のリテラルから回収する。
                    unresolved.append({"project": project, "item": tag, "value": raw})
    return projects, owners, registrations, unresolved


def strongly_connected(graph):
    """反復 DFS の Kosaraju。大きな include 連鎖でも Python の再帰深さに依存しない。"""
    reverse = {node: [] for node in graph}
    for node, neighbors in graph.items():
        for target in neighbors:
            reverse[target].append(node)

    order = []
    seen = set()
    for start in graph:
        if start in seen:
            continue
        seen.add(start)
        stack = [(start, iter(sorted(graph[start])))]
        while stack:
            node, iterator = stack[-1]
            target = next(iterator, None)
            if target is None:
                stack.pop()
                order.append(node)
            elif target not in seen:
                seen.add(target)
                stack.append((target, iter(sorted(graph[target]))))

    seen.clear()
    components = []
    for start in reversed(order):
        if start in seen:
            continue
        component = []
        stack = [start]
        seen.add(start)
        while stack:
            node = stack.pop()
            component.append(node)
            for target in reverse[node]:
                if target not in seen:
                    seen.add(target)
                    stack.append(target)
        if len(component) > 1 or start in graph[start]:
            components.append(sorted(component))
    return sorted(components, key=lambda group: (-len(group), group))


def path_to(graph, starts, targets):
    parents = dict.fromkeys(sorted(starts))
    queue = deque(parents)
    while queue:
        node = queue.popleft()
        if node in targets:
            trace = []
            while node is not None:
                trace.append(node)
                node = parents[node]
            return list(reversed(trace))
        for target in sorted(graph.get(node, ())):
            if target not in parents:
                parents[target] = node
                queue.append(target)
    return []


def module(path):
    return path.removeprefix(SOURCE_ROOT).split("/", 1)[0]


def check_rule(graph, starts, targets):
    direct = sorted((node, target) for node in starts for target in graph[node] & targets)
    return {"direct": direct, "path": path_to(graph, starts, targets)}


def collect(repo, revision):
    entries = tree_blobs(repo, revision)
    sources = {
        path for path in entries
        if path.startswith(SOURCE_ROOT) and PurePosixPath(path).suffix in SOURCE_SUFFIXES
    }
    metadata = {
        path for path in entries
        if posixpath.dirname(path) == PROJECT_ROOT and path.endswith((".Items.props", ".vcxproj"))
    }
    blobs = read_blobs(repo, entries, sources | metadata)
    projects, owners, registrations, item_refs = project_metadata({name: blobs[name] for name in metadata})
    tracked = {path.casefold(): path for path in entries}
    edges = []
    graph = {path: set() for path in sorted(sources)}
    module_edges = Counter()
    project_edges = defaultdict(list)
    for path in graph:
        for line, name, kind, conditions in includes(blobs[path]):
            target = resolve_include(path, name, kind, tracked) if kind != "macro" else None
            classification = category(kind, name, target, sources)
            edges.append({
                "from": path, "line": line, "spelling": name, "kind": kind, "to": target,
                "category": classification, "conditions": conditions,
            })
            if target in graph:
                graph[path].add(target)

    for path, neighbors in graph.items():
        for target in neighbors:
            if module(path) != module(target):
                module_edges[module(path), module(target)] += 1
            for origin in sorted(owners.get(path, ())):
                for destination in sorted(owners.get(target, ())):
                    if origin != destination:
                        project_edges[origin, destination].append((path, target))

    project_graph = {
        name: {row["to"] for row in links if row["to"] in projects} for name, links in projects.items()
    }
    foundation = {path for path in graph if "Raven.Foundation" in owners.get(path, ())}
    runtime = {path for path in graph if "Raven.Runtime" in owners.get(path, ())} - foundation
    rules = {
        "Math → Physics": check_rule(graph, {path for path in graph if module(path) == "Math"},
                                     {path for path in graph if module(path) == "Physics"}),
        "Foundation → Runtime 専有ソース": check_rule(graph, foundation, runtime),
    }
    rules["Foundation → Runtime の ProjectReference"] = check_rule(
        project_graph, {"Raven.Foundation"} & project_graph.keys(), {"Raven.Runtime"}
    )
    reference_gaps = [
        {"from": left, "to": right, "file_pairs": sorted(pairs)}
        for (left, right), pairs in sorted(project_edges.items())
        if not path_to(project_graph, [left], {right})
    ]

    return {
        "revision": revision, "sources": sorted(sources), "edges": edges, "projects": projects,
        "owners": {path: sorted(names) for path, names in sorted(owners.items())},
        "registrations": registrations, "item_expressions": item_refs,
        "file_cycles": strongly_connected(graph), "project_cycles": strongly_connected(project_graph),
        "module_edges": [[a, b, count] for (a, b), count in sorted(module_edges.items())],
        "project_header_edges": [[a, b, len(pairs)] for (a, b), pairs in sorted(project_edges.items())],
        "project_reference_gaps": reference_gaps,
        "rules": rules,
    }


def header_inline_pair(group):
    if len(group) != 2:
        return False
    left, right = map(PurePosixPath, group)
    return (left.with_suffix("") == right.with_suffix("")
            and ".inl" in {left.suffix, right.suffix}
            and bool({left.suffix, right.suffix} & {".h", ".hpp"}))


def short(path):
    return path.removeprefix(SOURCE_ROOT)


def report(data):
    categories = Counter(edge["category"] for edge in data["edges"])
    conditional = sum(bool(edge["conditions"]) for edge in data["edges"])
    unregistered = set(data["sources"]) - data["owners"].keys()
    missing = data["owners"].keys() - set(data["sources"])
    paired = sum(header_inline_pair(group) for group in data["file_cycles"])
    generated = [name for name in data["sources"] if "generated" in name.casefold()]
    lines = [
        "# Raven CS0 — CSV06 include 依存解析", "",
        f"固定コミット `{data['revision']}`。Git tree の `Root/Root/Raven` 内 C/C++ ソースを対象とする。"
        "プロジェクトと登録は `Root/Root` の `.vcxproj` と直接 import する `.Items.props` を照合した。", "",
        "## 再現", "", "```powershell",
        f"python scripts/audit-cs0-includes.py --commit {data['revision']} `",
        "    --report artifacts/csv06/include-report.md --json artifacts/csv06/include-graph.json",
        "```", "",
        "JSON にファイル単位の全 include、行、条件、解決先、プロジェクト登録、循環を保存する。"
        "下の集計は重複 include 指示を数え、モジュール・プロジェクト間の表は重複を除いたファイル対を数える。", "",
        "## 集計", "",
        f"- 対象 {len(data['sources'])} ファイル、include 指示 {len(data['edges'])} 件、うち条件付き {conditional} 件。",
        f"- 登録なし {len(unregistered)} ファイル、対象 tree に対応ファイルが見つからない登録 {len(missing)} 件"
        f"（パス単位）、命名上の追跡済み生成物 {len(generated)} ファイル。",
        f"- 同じパスの stem を持つヘッダーと `.inl` の2ノード循環 {paired} 件。その他のファイル循環 "
        f"{len(data['file_cycles']) - paired} 件、ProjectReference 循環 {len(data['project_cycles'])} 件。", "",
        "| 解決分類 | 件数 |", "|---|---:|",
    ]
    lines.extend(f"| {name} | {count} |" for name, count in sorted(categories.items()))
    lines.extend(["", "## 禁止依存の確認", "", "| 規則 | 直接 | 到達経路の例 |", "|---|---:|---|"])
    for name, result in data["rules"].items():
        path = " → ".join(f"`{short(item)}`" for item in result["path"]) or "検出なし"
        lines.append(f"| {name} | {len(result['direct'])} | {path} |")

    lines.extend(["", "## ProjectReference", "", "| プロジェクト | 参照先 |", "|---|---|"])
    for project, links in sorted(data["projects"].items()):
        names = ", ".join(sorted({link["to"] for link in links})) or "—"
        lines.append(f"| {project} | {names} |")
    lines.extend(["", "## 登録プロジェクト間の include", "",
                  "| 参照元 | 参照先 | ファイル対 |", "|---|---|---:|"])
    lines.extend(f"| {left} | {right} | {count} |" for left, right, count in data["project_header_edges"])
    lines.extend(["", "ProjectReference に到達経路のない include の例。", "",
                  "| 参照元 | 参照先 | ファイル対 | 例 |", "|---|---|---:|---|"])
    for gap in data["project_reference_gaps"]:
        pairs = gap["file_pairs"]
        source, target = pairs[0]
        lines.append(f"| {gap['from']} | {gap['to']} | {len(pairs)} | `{short(source)}` → `{short(target)}` |")
    if not data["project_reference_gaps"]:
        lines.append("| — | — | 0 | 検出なし |")
    lines.extend(["", "## モジュール間の include", "", "括弧内はファイル対数。", "",
                  "| 参照元 | 参照先 |", "|---|---|"])
    by_module = defaultdict(list)
    for left, right, count in data["module_edges"]:
        by_module[left].append(f"{right} ({count})")
    for left, references in sorted(by_module.items()):
        lines.append(f"| {left} | {', '.join(references)} |")

    lines.extend(["", "## ヘッダー／同名 inl 以外のファイル循環", ""])
    groups = [group for group in data["file_cycles"] if not header_inline_pair(group)]
    lines.extend("- " + ", ".join(f"`{short(name)}`" for name in group) for group in groups)
    if not groups:
        lines.append("検出なし。")
    if data["project_cycles"]:
        lines.extend(["", "ProjectReference 循環", ""])
        lines.extend("- " + ", ".join(group) for group in data["project_cycles"])
    lines.extend(["", "## 静的解析の境界", "",
        "- 条件付き include は全分岐を保守的に加算した。構成・プリプロセッサの展開や、同時に成立する条件の判定は行わない。",
        "- 引用形式では参照元直下を先に、両形式で追跡済みの `Root/Root/include` と `Root/Root` を照合した。"
        "標準ライブラリ、SDK、パッケージ、プロパティ展開、追加探索順は MSBuild 実行時に決まる。",
        "- 追跡済み生成物は通常ソースとして扱う。未追跡生成物や強制 include、推移的な MSBuild import、"
        "マクロ展開後の include はこのグラフの外側。未解決は実装欠落やビルドエラーを意味しない。",
        "- 同名ヘッダー／inl の相互 include は慣用的な構成も含む。他のファイル循環やプロジェクト境界越えは、"
        "ファイル所有と条件を照合するための静的候補。ビルド順序やリンク依存の証明は ProjectReference と個別に扱う。",
        "",
    ])
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--commit", required=True, help="監査する Git コミット")
    parser.add_argument("--report", type=Path, help="Markdown 出力先。省略時は標準出力")
    parser.add_argument("--json", type=Path, help="ファイル単位のグラフ出力先")
    args = parser.parse_args()
    repo = Path(__file__).resolve().parent.parent
    revision = git(repo, "rev-parse", "--verify", "--end-of-options", args.commit + "^{commit}").decode().strip()
    data = collect(repo, revision)
    markdown = report(data)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(markdown, encoding="utf-8", newline="\n")
    else:
        print(markdown, end="")
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
