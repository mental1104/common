import json
import os
from pathlib import Path
import subprocess
import sys
import unittest
from xml.etree import ElementTree

from tools.ci import check_gate, check_mq_tests


def results(*languages):
    routes = {name: "true" if name in languages else "false" for name in check_gate.LANGUAGES}
    needs = {"changes": {"result": "success", "outputs": routes}}
    for language, enabled in routes.items():
        needs[language] = {"result": "success" if enabled == "true" else "skipped"}
    return needs


class GateTests(unittest.TestCase):
    def test_pr_and_push(self):
        # 单语言变更只要求该通道成功，纯文档变更允许全部跳过。
        check_gate.check(results("golang"), manual=False)
        check_gate.check(results(), manual=False)
        check_gate.check(results(*check_gate.LANGUAGES), manual=False)

    def test_manual_requires_every_language(self):
        needs = results(*check_gate.LANGUAGES)
        needs["changes"] = {"result": "skipped"}
        check_gate.check(needs, manual=True)
        needs["cpp"]["result"] = "skipped"
        with self.assertRaisesRegex(ValueError, "cpp"):
            check_gate.check(needs, manual=True)

    def test_failed_or_missing_routing(self):
        needs = results()
        needs["changes"]["result"] = "failure"
        with self.assertRaisesRegex(ValueError, "routing"):
            check_gate.check(needs, manual=False)
        needs = results()
        del needs["changes"]["outputs"]["java"]
        with self.assertRaisesRegex(ValueError, "java"):
            check_gate.check(needs, manual=False)

    def test_failed_required_job_exits_nonzero(self):
        needs = results("golang")
        for status in ("failure", "cancelled", "skipped"):
            with self.subTest(status=status):
                needs["golang"]["result"] = status
                proc = subprocess.run(
                    [sys.executable, check_gate.__file__],
                    env=dict(os.environ, GITHUB_EVENT_NAME="pull_request", GATE_NEEDS=json.dumps(needs)),
                    capture_output=True, text=True,
                )
                self.assertEqual(proc.returncode, 1)
                self.assertIn("golang: expected success, got " + status, proc.stderr)

    def test_workflows_only_tolerate_artifacts_and_negative_checks(self):
        workflows = Path(__file__).resolve().parents[2] / ".github" / "workflows"
        for language in check_gate.LANGUAGES:
            text = (workflows / (language + ".yml")).read_text()
            for step in text.split("      - name: "):
                if "continue-on-error:" not in step:
                    continue
                name = step.splitlines()[0]
                if name.startswith("verify-uninstall-"):
                    step_id = step.split("id: ")[1].splitlines()[0]
                    self.assertIn(f"steps.{step_id}.outcome != 'failure'", text)
                else:
                    self.assertTrue(name.startswith(("Export coverage", "Extract cov.json",
                                                     "Stash coverage", "Upload coverage",
                                                     "Collect and upload coverage")), name)

    def test_required_mq_suites(self):
        report = ElementTree.Element("testsuite")
        for module in ("test_pulsar", "test_kafka"):
            ElementTree.SubElement(report, "testcase", classname=f"test.test_mq.{module}.TestClient")
        with self.assertRaisesRegex(ValueError, "schema_registry"):
            check_mq_tests.check(report)
        ElementTree.SubElement(report, "testcase", classname="test_mq.test_pulsar_schema_registry_compat")
        check_mq_tests.check(report)
        ElementTree.SubElement(report[0], "skipped")
        with self.assertRaisesRegex(ValueError, "skipped"):
            check_mq_tests.check(report)
