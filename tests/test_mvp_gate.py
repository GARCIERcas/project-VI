"""Offline Project VI acceptance metadata gate. Reads only the supplied JSON."""
import argparse
import json
from pathlib import Path
import re
import sys
import unittest

_SHA = re.compile(r"[0-9a-f]{64}")
_SCHEMAS = {
    "windows_synthetic": ("windows_x64", {"exit_observed", "timeout_observed"}),
    "authorized_title": ("authorized_xbox_title", {"frame_observed", "input_response_observed"}),
}


def present(value):
    return isinstance(value, str) and bool(value.strip())


def evaluate(raw):
    raw = raw if isinstance(raw, dict) else {}
    version_ok = type(raw.get("schema_version")) is int and raw["schema_version"] == 2
    stages = {}
    for stage, (kind, observations) in _SCHEMAS.items():
        record = raw.get(stage)
        issues = [] if version_ok else ["unsupported_schema_version"]
        if not isinstance(record, dict):
            issues.append("missing_stage_record")
        else:
            if record.get("kind") != kind:
                issues.append("wrong_fixture_kind")
            if not present(record.get("run_id")):
                issues.append("missing_run_id")
            digest = record.get("evidence_sha256")
            if not isinstance(digest, str) or not _SHA.fullmatch(digest):
                issues.append("invalid_evidence_sha256")
            for observation in sorted(observations):
                if record.get(observation) is not True:
                    issues.append("missing_" + observation)
            if stage == "authorized_title":
                if record.get("synthetic") is not False:
                    issues.append("real_execution_not_indicated")
                frames = record.get("presented_game_frames")
                duration = record.get("measurement_duration_ms")
                if type(frames) is not int or frames < 1:
                    issues.append("invalid_presented_game_frames")
                if type(duration) is not int or duration < 5000:
                    issues.append("invalid_measurement_duration_ms")
                elif type(frames) is int and frames > 0 and frames * 1000 < duration * 2:
                    issues.append("below_2_fps")
                for field in ("authorization_ref", "review_ref", "title_id"):
                    if not present(record.get(field)):
                        issues.append("missing_" + field)
            elif record.get("synthetic") is not True:
                issues.append("synthetic_execution_not_indicated")
        stages[stage] = {"result": "block" if issues else "pass", "reasons": issues}
    return {
        "result": "pass" if all(item["result"] == "pass" for item in stages.values()) else "block",
        "basis": "submitted_metadata_only_not_independently_verified",
        "stages": stages,
    }


class GateTests(unittest.TestCase):
    def setUp(self):
        # Fabricated values are test inputs, never acceptance evidence.
        self.synthetic = {
            "kind": "windows_x64", "synthetic": True, "run_id": "test-run",
            "evidence_sha256": "a" * 64, "exit_observed": True,
            "timeout_observed": True,
        }
        self.title = {
            "kind": "authorized_xbox_title", "synthetic": False, "run_id": "test-title-run",
            "evidence_sha256": "b" * 64, "authorization_ref": "mock-auth",
            "review_ref": "mock-review", "title_id": "mock-title",
            "frame_observed": True, "input_response_observed": True,
            "presented_game_frames": 10, "measurement_duration_ms": 5000,
        }

    def test_synthetic_cannot_clear_title_gate(self):
        result = evaluate({"schema_version": 2, "windows_synthetic": self.synthetic})
        self.assertEqual(result["stages"]["windows_synthetic"]["result"], "pass")
        self.assertEqual(result["stages"]["authorized_title"]["result"], "block")
        self.assertEqual(result["result"], "block")

    def test_synthetic_title_is_rejected(self):
        result = evaluate({"schema_version": 2, "authorized_title": dict(self.title, synthetic=True)})
        self.assertIn("real_execution_not_indicated",
                      result["stages"]["authorized_title"]["reasons"])

    def test_requires_both_observations_and_authorization(self):
        self.title.update(input_response_observed=1, authorization_ref="")
        result = evaluate({"schema_version": 2, "authorized_title": self.title})
        self.assertEqual(result["stages"]["authorized_title"]["reasons"],
                         ["missing_input_response_observed", "missing_authorization_ref"])

    def test_complete_metadata_is_not_independent_verification(self):
        result = evaluate({"schema_version": 2, "windows_synthetic": self.synthetic,
                           "authorized_title": self.title})
        self.assertEqual(result["result"], "pass")
        self.assertEqual(result["basis"], "submitted_metadata_only_not_independently_verified")

    def test_frame_rate_requires_measured_game_frames(self):
        for changes, reason in [
            ({"presented_game_frames": 9}, "below_2_fps"),
            ({"presented_game_frames": True}, "invalid_presented_game_frames"),
            ({"measurement_duration_ms": 4999}, "invalid_measurement_duration_ms"),
            ({"measurement_duration_ms": 5001}, "below_2_fps"),
        ]:
            with self.subTest(changes=changes):
                result = evaluate({"schema_version": 2,
                                   "authorized_title": dict(self.title, **changes)})
                self.assertIn(reason, result["stages"]["authorized_title"]["reasons"])

    def test_invalid_schema_blocks(self):
        result = evaluate({"schema_version": True, "windows_synthetic": self.synthetic,
                           "authorized_title": self.title})
        self.assertEqual(result["result"], "block")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--self-test", action="store_true")
    mode.add_argument("--evidence", type=Path)
    args = parser.parse_args()
    if args.self_test:
        suite = unittest.defaultTestLoader.loadTestsFromTestCase(GateTests)
        return 0 if unittest.TextTestRunner().run(suite).wasSuccessful() else 1
    try:
        record = json.loads(args.evidence.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, ValueError):
        print(json.dumps({"result": "block", "reason": "unreadable_evidence_json"}))
        return 2
    result = evaluate(record)
    print(json.dumps(result, indent=2))
    return 0 if result["result"] == "pass" else 1


if __name__ == "__main__":
    sys.exit(main())
