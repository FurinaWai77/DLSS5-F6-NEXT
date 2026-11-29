"""Join source-bound NR outcomes to accepted FG backbuffer tags in one Guide Trace export."""

import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re


FINAL_COLOUR, NR_OUTCOME, SOURCE_GUIDES = 3, 8, 9
FG_CONSUMER = 2
NO_WRITE, WRITTEN_ORDERED, FAILED_UNCERTAIN = range(3)
SOURCE_FIELDS = ("source", "epoch", "feature", "configuration", "owner")
ENDPOINT_FIELDS = ("colour", "queue", "fenceValue")
MAX_UINT64 = (1 << 64) - 1


def uint(value):
    return type(value) is int and 0 <= value <= MAX_UINT64


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def sha256(value):
    return isinstance(value, str) and re.fullmatch(r"[0-9a-fA-F]{64}", value) is not None


def no_duplicates(pairs):
    result = {}
    for name, value in pairs:
        require(name not in result, f"duplicate JSON field: {name}")
        result[name] = value
    return result


def source_key(event):
    return (event["source"], *(event["facts"][name] for name in SOURCE_FIELDS[1:]))


def endpoint(event):
    return tuple(event["facts"][name] for name in ENDPOINT_FIELDS)


def classify(outcomes, tags):
    if len(tags) > 1:
        return "conflicting_endpoint_observations"
    if not tags:
        if any(event["facts"]["nrResult"] == FAILED_UNCERTAIN for event in outcomes):
            return "nr_failure_observed"
        return "tag_not_observed"
    tag, = tags
    preceding = [event for event in outcomes if event["sequence"] < tag["sequence"]]
    if not preceding:
        return "outcome_not_observed" if not outcomes else "conflicting_endpoint_observations"
    if len(preceding) != 1 or len(preceding) != len(outcomes):
        return "conflicting_endpoint_observations"
    outcome, = preceding
    tag_result = tag["facts"]["nrResult"]
    if (tag_result == FAILED_UNCERTAIN or tag_result != outcome["facts"]["nrResult"] or
            tag["facts"]["nrReason"] != outcome["facts"]["nrReason"] or endpoint(tag) != endpoint(outcome)):
        return "conflicting_endpoint_observations"
    colour, queue, fence_value = endpoint(tag)
    if not colour or not queue or (tag_result == WRITTEN_ORDERED and not 0 < fence_value < MAX_UINT64):
        return "conflicting_endpoint_observations"
    if tag_result == WRITTEN_ORDERED:
        return "ordered_nr_submission_and_tag_accepted"
    return "no_present_nr_write_and_tag_accepted"


def analyze(document, expected_pid, expected_disk_sha256, evaluate_ordinal=None):
    require(document["schema"] == "f6.guide-trace.v2" and document["observationOnly"] is True,
            "expected a Guide Trace v2 observation export")
    require(uint(expected_pid) and expected_pid > 0 and uint(document["pid"]) and document["pid"] == expected_pid,
            "trace PID does not match the intended session")
    disk_sha = document["diskDllSHA"]
    require(sha256(disk_sha) and sha256(expected_disk_sha256) and disk_sha.upper() == expected_disk_sha256.upper(),
            "trace disk DLL SHA256 does not match the intended artifact")
    require(evaluate_ordinal is None or (uint(evaluate_ordinal) and evaluate_ordinal > 0), "invalid Evaluate ordinal")
    snapshot_known, dropped = document["traceSnapshotKnown"], document["droppedEvents"]
    require(type(snapshot_known) is bool and uint(dropped), "invalid snapshot metadata")
    events = document.get("events", [])
    require(isinstance(events, list) and len(events) <= 512, "invalid event ring")
    require(snapshot_known or not events, "unknown trace snapshot cannot contain events")

    sources, receipts = defaultdict(list), defaultdict(list)
    previous_sequence = 0
    unkeyed_tag_count = 0
    for event in events:
        sequence = event["sequence"]
        require(uint(sequence) and sequence > previous_sequence, "event sequences must be unique and increasing")
        previous_sequence = sequence
        facts = event["facts"]
        kind = facts["kind"]
        require(uint(kind) and uint(event["consumer"]), "invalid event kind or consumer")
        if event["consumer"] != FG_CONSUMER or kind not in (SOURCE_GUIDES, NR_OUTCOME, FINAL_COLOUR):
            continue
        key, tick = source_key(event), event["sourceTick"]
        require(all(uint(value) for value in (*key, tick)), "invalid FG source identity")
        if kind == SOURCE_GUIDES:
            require(uint(facts["evaluateOrdinal"]), "invalid source Evaluate ordinal")
            if all(key):
                sources[key].append(event)
            continue
        require(facts["nrOutcomeKnown"] is True and uint(facts["nrResult"]) and
                facts["nrResult"] <= FAILED_UNCERTAIN and uint(facts["nrReason"]) and
                all(uint(value) for value in endpoint(event)) and uint(event["picture"]),
                "invalid NR outcome or FG tag observation")
        if all(key) and tick:
            receipts[key, tick].append(event)
        elif kind == FINAL_COLOUR:
            unkeyed_tag_count += 1

    receipt_counts = Counter(key for key, _ in receipts)
    rows = []
    for (key, tick), group in sorted(receipts.items(), key=lambda entry: entry[1][0]["sequence"]):
        markers = sources.get(key, ())
        ordinal = None
        if len(markers) == receipt_counts[key] == 1 and markers[0]["sequence"] < group[0]["sequence"]:
            ordinal = markers[0]["facts"]["evaluateOrdinal"] or None
        if evaluate_ordinal is not None and ordinal != evaluate_ordinal:
            continue
        outcomes = [event for event in group if event["facts"]["kind"] == NR_OUTCOME]
        tags = [event for event in group if event["facts"]["kind"] == FINAL_COLOUR]
        rows.append({**dict(zip(SOURCE_FIELDS, key)), "sourceTick": tick, "evaluateOrdinal": ordinal,
                     "status": classify(outcomes, tags), "outcomes": [describe(event) for event in outcomes],
                     "acceptedTags": [describe(event) for event in tags]})
    return {
        "schema": "f6.nr-fg-endpoint-report.v1", "pid": expected_pid, "diskDllSHA": disk_sha.upper(),
        "traceSnapshotKnown": snapshot_known, "droppedEvents": dropped,
        "requestedEvaluateOrdinal": evaluate_ordinal, "unkeyedAcceptedTags": unkeyed_tag_count,
        "matchingReceiptGroupsObserved": bool(rows),
        "counts": dict(Counter(row["status"] for row in rows)), "sources": rows,
        "limitations": ["Disk identity only; loaded DLL bytes not authenticated.",
                        "Ordered NR submission is not GPU completion, corrected pixels or writeback readback.",
                        "The tag is SDK acceptance, not proof of FG consumption, generated pixels or scanout.",
                        "No Present NR write does not rule out source NR; unobserved events are not failures."],
    }


def describe(event):
    facts = event["facts"]
    return {"sequence": event["sequence"], "picture": event["picture"], "nrResult": facts["nrResult"],
            "nrReason": facts["nrReason"], **dict(zip(ENDPOINT_FIELDS, endpoint(event)))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--pid", required=True, type=int)
    parser.add_argument("--disk-sha256", required=True)
    parser.add_argument("--evaluate-ordinal", type=int)
    args = parser.parse_args()
    try:
        with args.trace.open("rb") as source:
            limit = 4 * 1024 * 1024
            raw = source.read(limit + 1)
        require(len(raw) <= limit, "trace exceeds 4 MiB")
        document = json.loads(raw.decode("utf-8-sig"), object_pairs_hook=no_duplicates)
        report = analyze(document, args.pid, args.disk_sha256, args.evaluate_ordinal)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(2, f"NR/FG endpoint trace rejected: {error}\n")
    report["inputSHA256"] = hashlib.sha256(raw).hexdigest()
    print(json.dumps(report, indent=2))
    return int(bool(report["counts"].keys() & {"conflicting_endpoint_observations", "nr_failure_observed"}))


if __name__ == "__main__":
    raise SystemExit(main())
