"""Command-line entry point for Loudness Control's local audio analysis."""

import argparse
from collections import Counter, defaultdict
from fnmatch import fnmatch
import json
import math
from pathlib import Path
import sys
from tempfile import NamedTemporaryFile

import numpy as np
import soundfile as sf

from audio_metrics import DOMAINS, analyse, check_pair, db, distribution, finite, read, relation, save_detail


ROOT = Path(__file__).resolve().parent


def index(folder):
    files = defaultdict(list)
    for path in sorted(folder.rglob("*")):
        if path.is_file() and path.suffix.lower() == ".wav" and not path.stem.lower().endswith("_delta"):
            files[path.name.casefold()].append(path)
    return files


def display(path):
    return path.relative_to(ROOT).as_posix()


def subfolder(domain, name):
    root = (ROOT / domain).resolve()
    folder = (root / name).resolve()
    if root not in folder.parents or not folder.is_dir():
        raise ValueError(f"Unknown {domain.lower()} folder: {name}")
    return folder


def unique(files, name, label):
    matches = files.get(name, ())
    if len(matches) > 1:
        raise ValueError(f"Ambiguous {label} filename: {', '.join(map(display, matches))}")
    return matches[0] if matches else None


def selected(args, name):
    match = lambda patterns: any(fnmatch(name, p.casefold()) for p in patterns)
    return (not args.include or match(args.include)) and not match(args.exclude)


def partition(args, name):
    return "held_out" if any(fnmatch(name, p.casefold()) for p in args.hold_out) else "development"


def delta_file(path):
    return path.with_name(path.stem+"_delta.wav")


def verify_delta(path, expected, rate):
    actual, sr = read(path)
    if sr != rate or actual.shape != expected.shape:
        return {"status": "format_mismatch", "rate_hz": sr, "shape": list(actual.shape)}
    pos = np.sqrt(np.mean((actual-expected)**2))
    neg = np.sqrt(np.mean((actual+expected)**2))
    scale = np.sqrt(np.mean(expected**2))
    tolerance = max(5e-5, 1e-5*scale)
    status = "ambiguous_near_null" if max(pos, neg) <= tolerance else (
        "verified" if pos <= tolerance else "reversed_polarity" if neg <= tolerance else "inconsistent")
    return {"status": status, "error_rms_dbfs": finite(db(pos*pos)), "reversed_error_rms_dbfs": finite(db(neg*neg))}


def manage_delta(source, processed, args):
    x, rate = read(source)
    y, other_rate = read(processed)
    timing = check_pair(x, y, rate, other_rate)
    dest = delta_file(processed)
    result = {"file": display(dest), "alignment": timing}
    if timing["status"] == "suspected_shift" or (timing["status"] == "uncertain" and not args.allow_uncertain):
        return result | {"status": "blocked_alignment"}
    expected = y-x
    if args.verify or (dest.exists() and not args.regenerate):
        return result | (verify_delta(dest, expected, rate) if dest.exists() else {"status": "missing_delta"})
    # Leave any existing delta available until the new WAV is fully written.
    with NamedTemporaryFile(dir=dest.parent, suffix=".wav", delete=False) as temp:
        temporary = Path(temp.name)
    try:
        sf.write(temporary, expected, rate, subtype="FLOAT")
        temporary.replace(dest)
    finally:
        temporary.unlink(missing_ok=True)
    return result | {"status": "written"}


def run_delta(args, raw):
    folder = subfolder("Result", args.batch) if args.batch else ROOT / "Reference"
    paths = index(folder)
    rows = []
    for name, matches in paths.items():
        if not selected(args, name):
            continue
        for path in matches:
            try:
                source = unique(raw, name, "raw")
                row = manage_delta(source, path, args) if source else {"status": "missing_raw"}
            except (OSError, RuntimeError, ValueError) as exc:
                row = {"status": "error", "error": str(exc)}
            rows.append({"processed": display(path), **row})
    statuses = Counter(row["status"] for row in rows)
    output = {"polarity": "processed_minus_raw", "counts": dict(statuses),
              "files": rows if args.detail else [r for r in rows if r["status"] not in ("written", "verified")]}
    okay = {"written", "verified", "ambiguous_near_null"}
    return output, int(not rows or any(status not in okay for status in statuses))


def catalogue(args):
    targets, context = {}, {}
    if args.batch:
        targets["result"] = index(subfolder("Result", args.batch))
    if args.category:
        folder = subfolder("Reference", args.category)
        targets["reference"] = index(folder)
        meta = folder / "meta.txt"
        if meta.exists():
            note = meta.read_text(encoding="utf-8-sig", errors="replace").strip()
            context["reference_intent"] = note if args.detail or len(note) <= 2400 else note[:2400]+"…"
            context["intent_file"] = display(meta)
        else:
            context["reference_intent"] = None
    return targets, context


def flatten(report):
    row = {}
    for key in ("dynamics", "spectral"):
        source = report["source"].get(key, {})
        for name in ("integrated_lufs", "crest_db", "rolloff95_hz", "centroid_hz", "transient_frame_fraction"):
            if source.get(name) is not None:
                row[f"raw.{name}"] = source[name]
    for label, result in report["transformations"].items():
        spec = result.get("spectral", {})
        dynamics = result.get("dynamics", {})
        v = dynamics.get("k_energy_change_db", {})
        fields = {"loudness_change_lu": dynamics.get("integrated_change_lu"),
                  "local_k_energy_p90_minus_p10_db": v["p90"]-v["p10"] if v.get("n") else None,
                  "unexplained_fraction": spec.get("static_fit_unexplained_fraction"),
                  "weak_input_bin_fraction": spec.get("output_fraction_in_weak_input_bins"),
                  "activity_vs_movement": result["activity_vs_tone_movement"]["spearman"]}
        for condition, entry in result["conditional"].items():
            movement = entry["tone_move_db_per_10ms"]
            fields[f"{condition}_movement"] = movement.get("median") if movement["n"] >= 5 else None
        row.update({f"{label}.{k}": v for k, v in fields.items() if v is not None})
    for key, value in list(row.items()):
        if key.startswith("result.") and "reference."+key[7:] in row:
            row["result_minus_reference."+key[7:]] = value-row["reference."+key[7:]]
    return row


def aggregate(rows):
    rows = [flatten(r) for r in rows]
    keys = sorted(set().union(*(r.keys() for r in rows)))
    columns = {key: np.array([r.get(key, np.nan) for r in rows]) for key in keys}
    relationships = {}
    for key, x in columns.items():
        if key not in ("raw.crest_db", "raw.rolloff95_hz", "raw.transient_frame_fraction"):
            continue
        for outcome, y in columns.items():
            if outcome.startswith(("reference.", "result.")) and outcome.endswith(
                    ("weak_input_bin_fraction", "local_k_energy_p90_minus_p10_db", "transient_movement")):
                relationships[f"{key} vs {outcome}"] = relation(x, y, minimum=5)
    return {"recordings": len(rows), "per_recording_distributions": {k: distribution(v) for k, v in columns.items()},
            "relationships": relationships}


def run_analysis(args, raw):
    targets, context = catalogue(args)
    names = set().union(*(group.keys() for group in targets.values())) if targets else set(raw)
    rows, issues, coverage = [], [], Counter()
    for name in sorted(names):
        if not selected(args, name):
            continue
        try:
            source = unique(raw, name, "raw")
            if source is None:
                raise ValueError("Missing raw recording")
            x, rate = read(source)
            aligned, data = {}, {}
            for label, files in targets.items():
                try:
                    path = unique(files, name, label)
                    if path is None:
                        coverage[f"{label}_missing"] += 1
                        continue
                    y, sr = read(path)
                    aligned[label] = check_pair(x, y, rate, sr)
                    status = aligned[label]["status"]
                    if status in ("suspected_shift", "uncertain"):
                        issues.append({"recording": source.name, "group": label, "alignment": aligned[label]})
                        if status == "suspected_shift" or not args.allow_uncertain:
                            continue
                    data[label] = y
                    coverage[f"{label}_analysed"] += 1
                except (OSError, RuntimeError, ValueError) as exc:
                    issues.append({"recording": source.name, "group": label, "error": str(exc)})
            if len(data) == 2:
                coverage["paired"] += 1
            start, end = (0, len(x)) if not args.time else (
                round(args.time[0]*rate), min(len(x), round(args.time[1]*rate)))
            if start >= end:
                raise ValueError("Selected time range contains no frames")
            source_metrics, comparisons, traces = analyse(
                x[start:end], rate, {k: y[start:end] for k, y in data.items()},
                args.domain or DOMAINS, start/rate, args.save_detail)
            rows.append({"recording": source.name, "partition": partition(args, name),
                         "rate_hz": rate, "channels": x.shape[1], "seconds": [start/rate, end/rate],
                         "source": source_metrics, "alignment": aligned, "transformations": comparisons})
            if traces:
                batch = Path(args.batch).name if args.batch else "reference"
                category = Path(args.category).name if args.category else "result"
                directory = ROOT / "Analysis" / f"{batch}-{category}"
                directory.mkdir(parents=True, exist_ok=True)
                save_detail(directory, source.stem, traces)
        except (OSError, RuntimeError, ValueError) as exc:
            issues.append({"recording": name, "error": str(exc)})
    groups = {p: aggregate([row for row in rows if row["partition"] == p]) for p in ("development", "held_out")}
    output = context | {"coverage": dict(coverage), "issues": issues, "groups": groups}
    if args.detail or len(rows) == 1:
        output["recordings"] = rows
    else:
        output["recordings"] = [{"recording": r["recording"], "partition": r["partition"],
                                 "largest_tone_moves_s": {k: v["largest_tone_moves_s"] for k, v in r["transformations"].items()},
                                 "largest_local_changes": {k: v["dynamics"]["largest_local_changes"]
                                                           for k, v in r["transformations"].items() if "dynamics" in v}}
                                for r in rows]
    if args.save_detail:
        output["detail_folder"] = "Analysis/"
    return output, int(not rows or (bool(targets) and not any(r["transformations"] for r in rows)))


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("raw", "reference", "result", "compare", "delta"):
        command = commands.add_parser(name)
        command.add_argument("--include", action="append", default=[], metavar="GLOB")
        command.add_argument("--exclude", action="append", default=[], metavar="GLOB")
        command.add_argument("--detail", action="store_true", help="include individual file records in JSON")
        command.add_argument("--allow-uncertain", action="store_true", help="accept inconclusive alignment, never a suspected shift")
        if name == "delta":
            scope = command.add_mutually_exclusive_group(required=True)
            scope.add_argument("--batch")
            scope.add_argument("--reference", action="store_true", help="scan all reference subdirectories")
            action = command.add_mutually_exclusive_group()
            action.add_argument("--verify", action="store_true")
            action.add_argument("--regenerate", action="store_true")
        else:
            command.set_defaults(batch=None, category=None)
            if name in ("result", "compare"):
                command.add_argument("--batch", required=True)
            if name in ("reference", "compare"):
                command.add_argument("--category", required=True)
            command.add_argument("--domain", choices=DOMAINS, action="append")
            command.add_argument("--time", nargs=2, type=float, metavar=("START", "END"))
            command.add_argument("--hold-out", action="append", default=[], metavar="GLOB")
            command.add_argument("--save-detail", action="store_true", help="save transformation CSV and SVG under Analysis/")
    args = parser.parse_args()
    if getattr(args, "time", None) and (not all(map(math.isfinite, args.time)) or not 0 <= args.time[0] < args.time[1]):
        parser.error("--time requires finite seconds with 0 <= START < END")
    return args


def main():
    args = parse_args()
    try:
        raw = index(ROOT / "Raw")
        report, status = run_delta(args, raw) if args.command == "delta" else run_analysis(args, raw)
    except (OSError, RuntimeError, ValueError) as exc:
        report, status = {"error": str(exc)}, 1
    print(json.dumps(report, ensure_ascii=True, allow_nan=False, separators=(",", ":")))
    return status


if __name__ == "__main__":
    sys.exit(main())
