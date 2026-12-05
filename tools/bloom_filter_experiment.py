"""Survey titles; compare Polynomial/Murmur Bloom speed and FPR, or reproduce legacy runs; stdlib only."""

import argparse
import csv
import hashlib
import io
import json
import math
from pathlib import Path
import platform
import random
import statistics
import subprocess


def upper95(fp, total):
    """Wilson upper bound; independent-query model, not a real-traffic guarantee."""
    z = 1.959963984540054
    p = fp / total
    return (p + z * z / (2 * total)
            + z * math.sqrt(p * (1 - p) / total + z * z / (4 * total * total))) / (1 + z * z / total)


def read_titles(path, delimiter):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter=delimiter))
    if not rows or any(None in row or row.get("title") is None for row in rows):
        raise ValueError(f"Invalid title table: {path}")
    return [row["title"].strip(" ") for row in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--benchmark", type=Path, required=True)
    parser.add_argument("--films", type=Path, default=Path("data/sample-reviewed/films.txt"))
    parser.add_argument("--source", type=Path, default=Path("tools/sample_films.csv"))
    parser.add_argument("--output-prefix", type=Path)
    parser.add_argument("--target-fpr", type=float, help="Calculate shared m/k from n/p instead of calibrating legacy Bloom")
    parser.add_argument("--capacity", type=int, help="Expected element count; defaults to dataset size")
    parser.add_argument("--compare-hashes", action="store_true", help="Compare polynomial and Murmur with identical m/k")
    parser.add_argument("--batches", type=int, default=9, help="Timing batches for hash comparison")
    parser.add_argument("--check", action="store_true", help="Check hash comparison without writing files")
    args = parser.parse_args()
    if args.capacity is not None and args.target_fpr is None:
        parser.error("--capacity requires --target-fpr")
    if args.compare_hashes and args.target_fpr is None:
        parser.error("--compare-hashes requires --target-fpr")
    if not 1 <= args.batches <= 101:
        parser.error("--batches must be 1..101")
    if args.check and (not args.compare_hashes or args.output_prefix is not None):
        parser.error("--check requires --compare-hashes and no --output-prefix")
    if not args.check and args.output_prefix is None:
        parser.error("--output-prefix is required unless using --check")
    outputs = [] if args.check else [Path(str(args.output_prefix) + suffix) for suffix in (".csv", ".json")]
    if any(path.exists() for path in outputs):
        raise ValueError("Output already exists; choose a new prefix")
    titles = read_titles(args.films, "|")
    existing = set(titles)
    if len(existing) != len(titles):
        raise ValueError("Dataset has duplicate exact titles")
    rng = random.Random(20261130)
    seen = set(existing)
    groups = {"real_unseen": [], "near_miss": [], "random_same_length": []}

    def append(group, title):
        title = title.strip(" ")
        if not title or title in seen or any(c in title for c in "\t\r\n|"):
            return False
        seen.add(title)
        groups[group].append(title)
        return True

    for title in sorted(set(read_titles(args.source, ",")) - existing):
        append("real_unseen", title)
    alphabet = sorted({c for title in titles for c in title if c.isalnum()})
    attempts = 0
    while len(groups["near_miss"]) < 10000:
        attempts += 1
        if attempts > 1000000:
            raise ValueError("Could not generate enough distinct near-miss titles")
        title = rng.choice(titles)
        position = rng.randrange(len(title))
        operation = rng.randrange(4)
        if operation == 0:
            changed = title[:position] + rng.choice(alphabet) + title[position + 1:]
        elif operation == 1:
            changed = title[:position] + rng.choice(alphabet) + title[position:]
        elif operation == 2:
            changed = title[:position] + title[position + 1:]
        else:
            changed = title.swapcase()
        append("near_miss", changed)
    attempts = 0
    while len(groups["random_same_length"]) < 20000:
        attempts += 1
        if attempts > 1000000:
            raise ValueError("Could not generate enough distinct random titles")
        append("random_same_length", "".join(rng.choices(alphabet + [" "], k=len(rng.choice(titles)))))

    lines = []
    split_sizes = {}
    for group, values in groups.items():
        rng.shuffle(values)
        midpoint = len(values) // 2
        for split, part in (("calibration", values[:midpoint]), ("holdout", values[midpoint:])):
            split_sizes[f"{split}/{group}"] = len(part)
            lines.extend(f"{split}\t{group}\t{title}\n" for title in part)
    query_input = "".join(lines)

    def run(*parameters):
        result = subprocess.run([str(args.benchmark.resolve()), str(args.films), *map(str, parameters)],
                                input=query_input, text=True, capture_output=True, check=True)
        return list(csv.DictReader(io.StringIO(result.stdout)))

    eligible = []
    if args.target_fpr is not None:
        capacity = len(titles) if args.capacity is None else args.capacity
        rows = (run("--compare", capacity, args.target_fpr, args.batches) if args.compare_hashes
                else run("--auto", capacity, args.target_fpr))
        matrix = next(row for row in rows if row["type"] == "confusion" and row["group"] == "all")
        selected = (int(matrix["m_bits"]), int(matrix["k"]))
        final_rows = rows
        selection_rule = "Formula from n/p; round m up to power of two; recalculate rounded optimal k; no empirical selection"
    else:
        rows = run()
        # Predeclared objective: <=1% Wilson upper FPR on calibration overall and both large groups.
        # Do not use holdout for selection. Real-unseen sample is too small for this gate.
        for row in rows:
            if row["type"] != "confusion" or row["split"] != "calibration" or row["group"] != "all":
                continue
            matching = [item for item in rows if item["type"] == "confusion"
                        and item["split"] == "calibration" and item["m_bits"] == row["m_bits"]
                        and item["k"] == row["k"]
                        and item["group"] in ("all", "near_miss", "random_same_length")]
            if all(int(item["fn"]) == 0 and upper95(int(item["fp"]), int(item["fp"]) + int(item["tn"])) <= .01
                   for item in matching):
                timing = next(item for item in rows if item["type"] == "gated"
                              and item["m_bits"] == row["m_bits"] and item["k"] == row["k"])
                eligible.append((int(row["m_bits"]), int(row["k"]), float(timing["median_ns"])))
        if not eligible:
            raise ValueError("No configuration meets the predeclared calibration target")
        smallest = min(item[0] for item in eligible)
        candidates = [item for item in eligible if item[0] == smallest]
        fastest = min(item[2] for item in candidates)
        selected = min((item for item in candidates if item[2] <= fastest * 1.10), key=lambda item: item[1])
        final_rows = run(selected[0], selected[1])
        selection_rule = "Calibration Wilson upper95 FPR <=1% overall/near/random; smallest m; smallest k within 10% of fastest gated median at that m"
    if args.compare_hashes:
        methods = {row["algorithm"] for row in rows}
        assert methods == {"polynomial31_131_wrap64", "polynomial31_131_modprimes", "murmur3_x64_128"}
        assert {(int(row["m_bits"]), int(row["k"])) for row in rows} == {selected}
        for row in rows:
            row["fpr"] = ""
            row["fpr_upper95"] = ""
            if row["type"] == "confusion":
                fp, tn = int(row["fp"]), int(row["tn"])
                assert int(row["fn"]) == 0
                expected_count = (sum(count for key, count in split_sizes.items() if key.startswith(row["split"] + "/"))
                                  if row["group"] == "all" else split_sizes[row["split"] + "/" + row["group"]])
                assert fp + tn == expected_count
                if row["group"] == "all":
                    assert int(row["tp"]) == len(titles)
                row["fpr"] = fp / (fp + tn)
                row["fpr_upper95"] = upper95(fp, fp + tn)
            else:
                assert math.isfinite(float(row["median_ns"])) and float(row["median_ns"]) > 0
        assert len(rows) == 33
    lengths = sorted(map(len, titles))
    summary = {
        "seed": 20261130, "platform": platform.platform(), "python": platform.python_version(),
        "film_file": str(args.films), "film_sha256": hashlib.sha256(args.films.read_bytes()).hexdigest(),
        "source_sha256": hashlib.sha256(args.source.read_bytes()).hexdigest(),
        "negative_queries_sha256": hashlib.sha256(query_input.encode()).hexdigest(),
        "films": len(titles), "unique_exact_titles": len(existing),
        "mean_codepoints": statistics.mean(lengths), "median_codepoints": statistics.median(lengths),
        "p95_codepoints": lengths[math.ceil(.95 * len(lengths)) - 1],
        "min_codepoints": lengths[0], "max_codepoints": lengths[-1],
        "mean_utf8_bytes": statistics.mean(len(title.encode()) for title in titles),
        "split_sizes": split_sizes,
        "algorithm": "polynomial_vs_murmur3" if args.compare_hashes else rows[0]["algorithm"],
        "algorithms": sorted({row["algorithm"] for row in rows}),
        "hash_seed": 0 if args.target_fpr is not None else None,
        "timing_batches": args.batches if args.compare_hashes else 3,
        "warmup_batches": 1,
        "expected_elements": args.capacity if args.capacity is not None else len(titles),
        "target_fpr": args.target_fpr, "selection_rule": selection_rule,
        "selected_m_bits": selected[0], "selected_k": selected[1], "bit_array_bytes": math.ceil(selected[0] / 64) * 8,
        "eligible": eligible, "final_selected_rows": final_rows,
        "limits": ["Synthetic negatives are not observed UI traffic", "Small real-unseen sample",
                   "Single machine/compiler; timings may vary", "Static filter; no mutation/aging experiment",
                   "Wilson bounds assume independent samples; related synthetic names weaken that model",
                   "Timing excludes validation, repository writes and index maintenance"],
    }
    if args.check:
        print("Bloom hash comparison checks passed: same m/k, no false negatives, valid confusion matrices and timings")
        return
    for path in outputs:
        path.parent.mkdir(parents=True, exist_ok=True)
    with outputs[0].open("x", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    with outputs[1].open("x", encoding="utf-8") as stream:
        json.dump(summary, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    print(json.dumps(summary, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
