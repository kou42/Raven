"""Regression tests for roadmap automation using temporary repositories."""
import json
from pathlib import Path
import tempfile
import unittest

from roadmap_common import check, check_metadata, front_matter, inventory


METADATA = """---
schema_version: 1
id: example
title: Example
category: math
document_type: roadmap
status: draft
verification: not-run
reviewed_at: "2027-01-01"
scope: Scope
status_evidence: Evidence
---
# Example
"""


class RoadmapTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.manifest = {"legacy": [], "domains": {"math": "Math"}, "known_missing_links": []}
        self.save_manifest()
        self.write("roadmap/README.md", "\n".join(
            f"<!-- roadmap:{key}:start -->\n<!-- roadmap:{key}:end -->"
            for key in ("summary", "domains", "inventory")) + "\n")
        self.write("roadmap/math/example.md", METADATA)

    def write(self, path, text):
        target = self.root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text, encoding="utf-8")

    def save_manifest(self):
        self.write("scripts/roadmap-legacy.json", json.dumps(self.manifest))

    def errors(self):
        return "\n".join(inventory(self.root)[2])

    def test_generation_is_idempotent_and_counts_status(self):
        original, generated, errors = check(self.root, True)
        self.assertEqual(errors, [])
        self.assertNotEqual(original, generated)
        self.assertIn("draft 1", generated)
        self.assertIn("math/example.md", generated)
        self.write("roadmap/README.md", generated)
        self.assertEqual(check(self.root, True), (generated, generated, []))

    def test_duplicate_and_invalid_yaml(self):
        with self.assertRaises(ValueError):
            front_matter(METADATA.replace("id: example", "id: example\nid: other"))
        with self.assertRaises(ValueError):
            front_matter("---\nid: example")

    def test_invalid_schema_values(self):
        for old, new in (("schema_version: 1", "schema_version: true"),
                         ("status: draft", "status: done"),
                         ("category: math", "category: core"),
                         ('"2027-01-01"', "2027-01-01"),
                         ('"2027-01-01"', '"2027-02-30"'),
                         ("verification: not-run", "verification: []")):
            with self.subTest(new=new):
                self.assertTrue(check_metadata("math/example.md", front_matter(METADATA.replace(old, new))))

    def test_record_cannot_have_status(self):
        data = front_matter(METADATA.replace("document_type: roadmap", "document_type: baseline"))
        self.assertTrue(check_metadata("math/example.md", data))

    def test_duplicate_id(self):
        self.write("roadmap/math/second.md", METADATA)
        self.assertIn("duplicate id", self.errors())

    def test_missing_and_self_dependency(self):
        self.write("roadmap/math/example.md", METADATA.replace("scope: Scope", "scope: Scope\ndependencies: [unknown, example]"))
        errors = self.errors()
        self.assertIn("unknown", errors)
        self.assertIn("self id example", errors)

    def test_superseded_requires_successor(self):
        self.write("roadmap/math/example.md", METADATA.replace("status: draft", "status: superseded"))
        self.assertIn("superseded_by is required", self.errors())

    def test_legacy_and_migration(self):
        self.write("roadmap/math/old.md", "# Old")
        self.assertIn("missing metadata", self.errors())
        self.manifest["legacy"].append({"path": "math/old.md", "document_type": "baseline", "status": "—", "note": "—"})
        self.save_manifest()
        self.assertEqual(self.errors(), "")
        self.write("roadmap/math/old.md", METADATA.replace("id: example", "id: old"))
        self.assertIn("remove migrated legacy entry", self.errors())
        (self.root / "roadmap/math/old.md").unlink()
        self.assertIn("stale legacy entry", self.errors())

    def test_old_directory(self):
        self.write("roadmap/closed/example.md", METADATA.replace("category: math", "category: closed"))
        self.assertIn("obsolete status folder", self.errors())

    def test_link_scope_and_exact_exception(self):
        self.write("roadmap/math/example.md", METADATA + "[old](missing.md)\n"
                   "```md\n[ignored](not-there.md)\n```\n"
                   "[historical](https://github.com/kou42/Raven/blob/1234567/missing.md)\n")
        self.write("docs/example.md", "[ignored](unrelated.md)\n[roadmap](../roadmap/math/example.md)")
        _, _, errors = check(self.root, True)
        self.assertEqual(len(errors), 1)
        self.assertIn("missing.md", errors[0])
        self.manifest["known_missing_links"].append({
            "source": "roadmap/math/example.md", "target": "roadmap/math/missing.md",
            "count": 1, "reason": "historical"})
        self.save_manifest()
        self.assertEqual(check(self.root, True)[2], [])
        self.write("roadmap/math/example.md", METADATA + "[old](missing.md)\n[extra](missing.md)")
        self.assertIn("new occurrence", check(self.root, True)[2][0])
        self.write("roadmap/math/example.md", METADATA)
        self.assertIn("stale known link", check(self.root, True)[2][0])

    def test_current_master_and_reference_links(self):
        self.write("docs/example.md", "[current](https://github.com/kou42/Raven/blob/master/roadmap/math/missing.md)\n"
                   "[ref]: ../roadmap/math/space%20name.md\n")
        errors = "\n".join(check(self.root, True)[2])
        self.assertIn("missing.md", errors)
        self.assertIn("space name.md", errors)


if __name__ == "__main__":
    unittest.main()
