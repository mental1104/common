"""Linux provisions both brokers. A missing or skipped suite is not a pass."""

import sys
from xml.etree import ElementTree


def check(report):
    required = {"test_kafka", "test_pulsar", "test_pulsar_schema_registry_compat"}
    passed = set()
    for case in report.iter("testcase"):
        modules = required.intersection(case.get("classname", "").split("."))
        if not modules:
            continue
        for tag in ("skipped", "error", "failure"):
            if case.find(tag) is not None:
                raise ValueError(f"{case.get('classname')}.{case.get('name')}: {tag}")
        passed.update(modules)
    if required - passed:
        raise ValueError("Missing MQ tests: " + ", ".join(sorted(required - passed)))


if __name__ == "__main__":
    check(ElementTree.parse(sys.argv[1]))
