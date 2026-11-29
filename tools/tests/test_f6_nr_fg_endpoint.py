"""Regression cases for the exported Guide Trace v2 NR/FG endpoint reader."""

from copy import deepcopy
from pathlib import Path
from runpy import run_path
import unittest


analyze = run_path(str(Path(__file__).resolve().parents[1] / "runtime" / "Analyze-F6NrFgEndpoint.py"))["analyze"]
DLL_SHA = "A" * 64


def event(sequence, kind, *, source=31, source_tick=900, owner=7, colour=123, queue=456, fence=18, result=1):
    return {"sequence": sequence, "source": source, "sourceTick": source_tick,
            "picture": 88 if kind == 3 else 0, "providerFrame": 50 if kind == 3 else 0,
            "consumer": 2, "stage": "submitted", "resultKnown": False, "apiResult": 0,
            "facts": {"kind": kind, "owner": owner, "epoch": 2, "feature": 3, "configuration": 4,
                      "colour": colour, "queue": queue, "fenceValue": fence, "nrResult": result,
                      "nrReason": 0, "nrOutcomeKnown": kind in (3, 8),
                      "evaluateOrdinal": 112 if kind == 9 else 0}}


def export(*events):
    return {"schema": "f6.guide-trace.v2", "pid": 99, "diskDllSHA": DLL_SHA, "observationOnly": True,
            "loadedMemoryKnown": False, "traceSnapshotKnown": True, "droppedEvents": 0, "events": list(events)}


class EndpointTest(unittest.TestCase):
    def read(self, *events, ordinal=None):
        return analyze(export(*events), 99, DLL_SHA.lower(), ordinal)

    def test_actual_trace_join_uses_source_clock_not_present_or_sdk_frame(self):
        report = self.read(event(10, 9, source_tick=0), event(11, 8), event(12, 3), ordinal=112)
        self.assertEqual(report["counts"], {"ordered_nr_submission_and_tag_accepted": 1})
        self.assertEqual(report["sources"][0]["acceptedTags"][0]["picture"], 88)
        self.assertTrue(any("not proof of FG consumption" in line for line in report["limitations"]))
        self.assertFalse(self.read(event(10, 9, source_tick=0), event(11, 8), event(12, 3),
                                   ordinal=31)["matchingReceiptGroupsObserved"])

    def test_no_finished_picture_nr_still_has_accepted_tag(self):
        self.assertEqual(self.read(event(11, 8, fence=0, result=0), event(12, 3, fence=0, result=0))["counts"],
                         {"no_present_nr_write_and_tag_accepted": 1})

    def test_missing_optional_observations_and_only_ordered(self):
        self.assertEqual(self.read(event(11, 8), event(12, 7), event(13, 4))["counts"], {"tag_not_observed": 1})
        self.assertEqual(self.read(event(12, 3))["counts"], {"outcome_not_observed": 1})
        self.assertEqual(self.read(event(12, 3, source_tick=0))["unkeyedAcceptedTags"], 1)
        self.assertEqual(self.read()["counts"], {})

    def test_missing_or_ambiguous_evaluate_ordinal_never_derived_from_source(self):
        self.assertFalse(self.read(event(11, 8), event(12, 3), ordinal=31)["matchingReceiptGroupsObserved"])
        ambiguous = self.read(event(9, 9, source_tick=0), event(10, 9, source_tick=0), event(11, 8), event(12, 3))
        self.assertIsNone(ambiguous["sources"][0]["evaluateOrdinal"])

    def test_same_colour_ring_and_fence_do_not_cross_source(self):
        for mismatch in ({"source": 32}, {"source_tick": 901}, {"owner": 8}):
            with self.subTest(mismatch=mismatch):
                report = self.read(event(11, 8), event(12, 3, **mismatch))
                self.assertEqual(report["counts"], {"tag_not_observed": 1, "outcome_not_observed": 1})

    def test_same_source_rejects_mismatched_colour_queue_or_receipt(self):
        for mismatch in ({"colour": 124}, {"queue": 457}, {"fence": 19}, {"result": 0}):
            with self.subTest(mismatch=mismatch):
                self.assertEqual(self.read(event(11, 8), event(12, 3, **mismatch))["counts"],
                                 {"conflicting_endpoint_observations": 1})
        self.assertEqual(self.read(event(11, 8, fence=0), event(12, 3, fence=0))["counts"],
                         {"conflicting_endpoint_observations": 1})
        self.assertEqual(self.read(event(11, 8, result=2))["counts"], {"nr_failure_observed": 1})

    def test_same_source_needs_unique_ordered_observations(self):
        for events in ((event(11, 3), event(12, 8)), (event(10, 8), event(11, 8), event(12, 3)),
                       (event(10, 8), event(11, 3), event(12, 3))):
            with self.subTest(events=events):
                self.assertEqual(self.read(*events)["counts"], {"conflicting_endpoint_observations": 1})

    def test_fail_closed_on_bad_artifact_pid_or_event_ring(self):
        payload = export(event(11, 8), event(12, 3))
        with self.assertRaisesRegex(ValueError, "PID"):
            analyze(payload, 98, DLL_SHA)
        with self.assertRaisesRegex(ValueError, "SHA256"):
            analyze(payload, 99, "B" * 64)
        bad = deepcopy(payload)
        bad["events"][1]["sequence"] = 11
        with self.assertRaisesRegex(ValueError, "sequences"):
            analyze(bad, 99, DLL_SHA)


if __name__ == "__main__":
    unittest.main()
