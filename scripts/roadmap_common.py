"""Shared roadmap inventory, metadata and local-link checks."""
from collections import Counter
from datetime import date
import json
from pathlib import Path, PurePosixPath
import posixpath
import re
from urllib.parse import quote, unquote, urlsplit

import yaml

STATUSES = ("unreviewed", "draft", "planned", "in-progress", "validating",
            "completed", "on-hold", "cancelled", "superseded")
TYPES = {"roadmap", "baseline", "implementation-record", "validation",
         "analysis", "guide", "checklist"}
VERIFICATIONS = {"unknown", "not-run", "partial", "passed", "failed", "not-applicable"}
OLD = {"new", "proceed", "close", "closed"}
ID = re.compile(r"[A-Za-z0-9_-]+")
CATEGORY = re.compile(r"[a-z][a-z0-9_-]*")
LINK = re.compile(r"!?\[[^\]\n]*\]\(\s*(?:<([^>\n]+)>|([^\s)]+))")
REFERENCE = re.compile(r"^\s{0,3}\[[^\]\n]+\]:\s*(?:<([^>\n]+)>|([^\s]+))")
MARKERS = ("summary", "domains", "inventory")


class UniqueLoader(yaml.SafeLoader):
    """Reject duplicate YAML keys rather than silently overriding them."""


def unique_mapping(loader, node):
    result = {}
    for key_node, value_node in node.value:
        key = loader.construct_object(key_node)
        if not isinstance(key, str) or key in result:
            raise yaml.YAMLError(f"invalid or duplicate YAML key: {key!r}")
        result[key] = loader.construct_object(value_node)
    return result


UniqueLoader.add_constructor(
    yaml.resolver.BaseResolver.DEFAULT_MAPPING_TAG, unique_mapping)


def front_matter(text):
    lines = text.splitlines()
    if not lines or lines[0] != "---":
        return None
    if "---" not in lines[1:]:
        raise ValueError("unterminated YAML front matter")
    end = lines.index("---", 1)
    try:
        data = yaml.load("\n".join(lines[1:end]), Loader=UniqueLoader)
    except yaml.YAMLError as error:
        raise ValueError(str(error)) from error
    if not isinstance(data, dict):
        raise ValueError("front matter must be a mapping")
    return data


def nonempty(value):
    return isinstance(value, str) and bool(value.strip())


def member(value, choices):
    return isinstance(value, str) and value in choices


def check_metadata(path, data):
    errors = []
    def require(condition, message):
        if not condition:
            errors.append(f"{path}: {message}")

    require(type(data.get("schema_version")) is int and data["schema_version"] == 1,
            "schema_version must be integer 1")
    require(nonempty(data.get("id")) and ID.fullmatch(data["id"]), "invalid or missing id")
    require(nonempty(data.get("title")), "title must be a non-empty string")
    require(data.get("category") == PurePosixPath(path).parts[0], "category must match folder")
    kind = data.get("document_type")
    require(member(kind, TYPES), "invalid document_type")
    if kind == "roadmap":
        require(member(data.get("status"), STATUSES), "invalid or missing status")
        for key in ("scope", "status_evidence"):
            require(nonempty(data.get(key)), f"{key} must be a non-empty string")
        require("verification" in data, "verification is required")
        require("reviewed_at" in data, "reviewed_at is required")
    else:
        require("status" not in data, "non-roadmap documents cannot have status")
    if "verification" in data:
        require(member(data["verification"], VERIFICATIONS), "invalid verification")
    if "reviewed_at" in data:
        value = data["reviewed_at"]
        valid = isinstance(value, str) and re.fullmatch(r"\d{4}-\d{2}-\d{2}", value)
        if valid:
            try:
                date.fromisoformat(value)
            except ValueError:
                valid = False
        require(valid, "reviewed_at must be a quoted valid YYYY-MM-DD date")
    if data.get("status") == "superseded":
        require("superseded_by" in data, "superseded_by is required for superseded")
    for key in ("parent_id", "superseded_by"):
        if key in data:
            require(nonempty(data[key]) and ID.fullmatch(data[key]), f"invalid {key}")
    for key in ("tags", "dependencies"):
        if key in data:
            require(isinstance(data[key], list) and all(nonempty(v) for v in data[key]),
                    f"{key} must be a list of non-empty strings")
    return errors


def inventory(root):
    manifest = json.loads((root / "scripts/roadmap-legacy.json").read_text(encoding="utf-8"))
    base = root / "roadmap"
    legacy = {}
    errors = []
    for entry in manifest["legacy"]:
        path = entry["path"]
        if path in legacy:
            errors.append(f"{path}: duplicate legacy entry")
        legacy[path] = entry
    ids = {}
    references = []
    entries = []
    for file in sorted(base.rglob("*")):
        path = file.relative_to(base).as_posix()
        parts = PurePosixPath(path).parts
        if any(part.casefold() in OLD for part in parts[:-1] if file.is_file()) or (
                file.is_dir() and file.name.casefold() in OLD):
            errors.append(f"{path}: obsolete status folder")
        if not file.is_file() or path == "README.md":
            continue
        if len(parts) < 2 or not CATEGORY.fullmatch(parts[0]):
            errors.append(f"{path}: use a technical category directory")
        data = None
        if file.suffix.lower() == ".md":
            try:
                data = front_matter(file.read_text(encoding="utf-8-sig"))
            except ValueError as error:
                errors.append(f"{path}: {error}")
                continue
        if data is None:
            if path not in legacy:
                errors.append(f"{path}: missing metadata (not in legacy inventory)")
                continue
            entry = legacy.pop(path)
            kind = entry["document_type"]
            if kind == "roadmap":
                if not member(entry["status"], STATUSES) or not nonempty(entry["note"]):
                    errors.append(f"{path}: invalid legacy status or evidence")
            elif (kind not in TYPES and not (kind == "data (CSV)" and file.suffix.lower() == ".csv")
                  or entry["status"] != "—"):
                errors.append(f"{path}: invalid legacy document type/status")
            entries.append(entry)
            continue
        if path in legacy:
            errors.append(f"{path}: remove migrated legacy entry")
            legacy.pop(path)
        problems = check_metadata(path, data)
        errors.extend(problems)
        if problems:
            continue
        identifier = data["id"]
        if identifier in ids:
            errors.append(f"{path}: duplicate id {identifier} (also {ids[identifier]})")
        ids[identifier] = path
        for key in ("parent_id", "superseded_by"):
            if key in data:
                references.append((path, identifier, key, data[key]))
        for dependency in data.get("dependencies", []):
            references.append((path, identifier, "dependencies", dependency))
        kind = data["document_type"]
        note = "—"
        if kind == "roadmap":
            note = (f'{data["scope"]}；根拠: {data["status_evidence"]}；'
                    f'検証: {data["verification"]}；確認日: {data["reviewed_at"]}')
        entries.append({"path": path, "document_type": kind,
                        "status": data.get("status", "—"), "note": note})
    for path in legacy:
        errors.append(f"{path}: stale legacy entry (file missing)")
    for path, identifier, key, target in references:
        if target not in ids or target == identifier:
            errors.append(f"{path}: {key} references missing or self id {target}")
    return entries, manifest, errors


def cell(value):
    return value.replace("|", r"\|").replace("\n", " ").replace("\r", "")


def link(path, label):
    return f"[{cell(label)}]({quote(path, safe='/-_.~')})"


def generated_sections(entries, manifest):
    domains = Counter(PurePosixPath(e["path"]).parts[0] for e in entries)
    plans = [e for e in entries if e["document_type"] == "roadmap"]
    statuses = Counter(e["status"] for e in plans)
    md = sum(e["path"].lower().endswith(".md") for e in entries)
    summary = [
        f"- 現在の一覧: {len(entries)}件（Markdown {md}、その他 {len(entries)-md}）。計画{len(plans)}件、付随資料{len(entries)-len(plans)}件。本READMEは別集計。",
        "- 計画の状態: " + "、".join(f"{s} {statuses[s]}" for s in STATUSES) + "。付随資料は集計対象外。",
    ]
    domain_rows = ["| ディレクトリ | 責務 | 件数 |", "| --- | --- | ---: |"]
    inventory_rows = []
    for category in sorted(domains):
        description = manifest["domains"].get(category, "技術分野")
        domain_rows.append(f"| {link(category+'/', '`'+category+'/`')} | {cell(description)} | {domains[category]} |")
        inventory_rows.extend([f"### {category}/", "", "| 文書 | 種別 | 状態 | 判定範囲・根拠（計画のみ） |",
                               "| --- | --- | --- | --- |"])
        members = [e for e in entries if PurePosixPath(e["path"]).parts[0] == category]
        for e in sorted(members, key=lambda e: (e["document_type"] != "roadmap", e["path"].casefold(), e["path"])):
            path = e["path"]
            inventory_rows.append(f"| {link(path, PurePosixPath(path).name)} | {e['document_type']} | {e['status']} | {cell(e['note'])} |")
        inventory_rows.append("")
    return dict(zip(MARKERS, ("\n".join(summary), "\n".join(domain_rows),
                             "\n".join(inventory_rows).rstrip())))


def render_readme(original, entries, manifest):
    for key, content in generated_sections(entries, manifest).items():
        start = f"<!-- roadmap:{key}:start -->"
        end = f"<!-- roadmap:{key}:end -->"
        if original.count(start) != 1 or original.count(end) != 1 or original.index(start) >= original.index(end):
            raise ValueError(f"README: expected one ordered {key} marker pair")
        original = original[:original.index(start)+len(start)] + "\n" + content + "\n" + original[original.index(end):]
    return original


def markdown_links(text):
    fence = None
    for line in text.splitlines():
        match = re.match(r"^\s{0,3}(`{3,}|~{3,})", line)
        if match:
            token = match.group(1)
            if fence is None:
                fence = token
            elif token[0] == fence[0] and len(token) >= len(fence):
                fence = None
            continue
        if fence is not None:
            continue
        line = re.sub(r"(`+).*?\1", "", line)
        for match in LINK.finditer(line):
            yield match.group(1) or match.group(2)
        match = REFERENCE.match(line)
        if match:
            yield match.group(1) or match.group(2)


def local_target(source, raw):
    raw = raw.replace("\\", "/")
    if re.match(r"^[A-Za-z]:/", raw):
        return None
    try:
        url = urlsplit(raw)
    except ValueError:
        return None
    if url.scheme or url.netloc:
        if url.scheme != "https" or url.netloc.lower() != "github.com":
            return None
        match = re.match(r"^/kou42/Raven/(?:blob|tree)/master/(.*)$", url.path, re.IGNORECASE)
        if not match:
            return None
        return posixpath.normpath(unquote(match.group(1)))
    if not url.path:
        return None
    path = unquote(url.path)
    if path.startswith("/"):
        return posixpath.normpath(path.lstrip("/"))
    return posixpath.normpath(posixpath.join(posixpath.dirname(source), path))


def broken_links(root):
    sources = sorted((root / "roadmap").rglob("*.md"))
    sources += sorted((root / "docs").rglob("*.md"))
    if (root / "AGENTS.md").is_file():
        sources.append(root / "AGENTS.md")
    missing = Counter()
    for source in sources:
        path = source.relative_to(root).as_posix()
        for raw in markdown_links(source.read_text(encoding="utf-8-sig")):
            target = local_target(path, raw)
            if target is None:
                continue
            if not path.startswith("roadmap/") and not target.startswith("roadmap/"):
                continue
            if target == ".." or target.startswith("../") or not (root / target).exists():
                missing[(path, target)] += 1
    return missing


def check_links(root, manifest):
    missing = broken_links(root)
    known = Counter()
    errors = []
    for item in manifest["known_missing_links"]:
        key = (item["source"], item["target"])
        if key in known or type(item["count"]) is not int or item["count"] < 1 or not nonempty(item["reason"]):
            errors.append(f"invalid known link exception: {key}")
        known[key] = item["count"]
    for pair, count in sorted((missing-known).items()):
        errors.append(f"{pair[0]}: missing link {pair[1]} ({count} new occurrence(s))")
    for pair, count in sorted((known-missing).items()):
        errors.append(f"{pair[0]}: stale known link exception {pair[1]} ({count}); update manifest")
    return errors


def check(root, validate_links=False):
    entries, manifest, errors = inventory(root)
    readme = root / "roadmap/README.md"
    original = readme.read_text(encoding="utf-8")
    generated = render_readme(original, entries, manifest)
    if validate_links:
        errors.extend(check_links(root, manifest))
    return original, generated, errors
