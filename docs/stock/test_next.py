"""Exercise ordering and rejection paths with temporary records only."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import shutil
import tempfile
import unittest

SOURCE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("stock_reader", SOURCE / "next.py")
reader = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(reader)


class ReaderTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name).resolve()
        for doc in ("PLAN.md", "SPEC.md", "ENERGY.md", "README.md"):
            shutil.copyfile(SOURCE / doc, self.root / doc)
        (self.root / "progress").mkdir()

    def output(self, command="next", key=None):
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            reader.run(self.root, command, key)
        return buf.getvalue()

    def record(self, key, state="passed", artifact="result.txt"):
        data = dict(state=state, summary="Test fixture", next="Resume test")
        if state == "passed":
            folder = self.root / "evidence" / key
            folder.mkdir(parents=True, exist_ok=True)
            (folder / "result.txt").write_text("Fixture", encoding="utf-8")
            data.update(revision="fixture", commands="simulate", environment="temporary",
                        observed="synthetic", evidence=[artifact])
        (self.root / "progress" / (key + ".json")).write_text(json.dumps(data), encoding="utf-8")

    def test_complete_order(self):
        tasks, _, _ = reader.load_plan(self.root)
        self.assertEqual(len(tasks), 47)
        self.assertIn("PREVIEW ONLY", self.output("show", "R04"))
        for key in tasks:
            brief = self.output()
            self.assertIn(key + " pending READY", brief)
            self.assertIn(tasks[key][-1], brief)
            self.record(key)
        self.assertIn("All records passed", self.output())

    def test_block_and_resume(self):
        self.record("B01", "blocked")
        self.assertIn("No ready work", self.output())
        self.record("B01")
        self.record("B02", "blocked")
        self.assertIn("B04 pending READY", self.output())
        self.record("M01", "working")
        self.assertIn("M01 working READY", self.output())

    def test_premature_pass(self):
        self.record("R04")
        with self.assertRaisesRegex(ValueError, "R04 needs"):
            self.output()

    def test_invalid_evidence(self):
        for name in ("missing.txt", "../B01/result.txt", "../../PLAN.md"):
            self.record("B01", artifact=name)
            with self.assertRaisesRegex(ValueError, "invalid evidence"):
                self.output()

    def test_dependency_cycle(self):
        path = self.root / "PLAN.md"
        path.write_text(path.read_text("utf-8").replace("| B01 | - |", "| B01 | B02 |"), "utf-8")
        with self.assertRaisesRegex(ValueError, "later task"):
            self.output()


if __name__ == "__main__":
    unittest.main()
