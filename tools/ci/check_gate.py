"""Check the actual results of routed reusable workflows, including skipped jobs."""

import json
import os
import sys

LANGUAGES = ("cpp", "python", "golang", "rust", "dotnet", "java")


def check(needs, manual):
    changes = needs["changes"]
    if changes["result"] != ("skipped" if manual else "success"):
        raise ValueError("unexpected routing result: " + changes["result"])

    errors = []
    for language in LANGUAGES:
        route = "true" if manual else changes["outputs"].get(language)
        if route not in ("true", "false"):
            errors.append(f"{language}: missing or invalid route")
            continue
        expected = "success" if route == "true" else "skipped"
        actual = needs[language]["result"]
        if actual != expected:
            errors.append(f"{language}: expected {expected}, got {actual}")
    if errors:
        raise ValueError("\n".join(errors))


if __name__ == "__main__":
    try:
        check(json.loads(os.environ["GATE_NEEDS"]), os.environ["GITHUB_EVENT_NAME"] == "workflow_dispatch")
    except ValueError as error:
        sys.exit(str(error))
