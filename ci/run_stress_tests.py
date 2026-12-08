#!/usr/bin/env python3
# Copyright 2026 atframework
"""Run comprehensive multi-module stress tests for atframe_utils and emit a unified summary."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time


CPP_STRESS_MODULES = (
    ("algorithm", "stress_algorithm"),
    ("memory", "stress_memory"),
    ("concurrency", "stress_concurrency"),
    ("string_and_config", "stress_string_and_config"),
    ("time_and_wal", "stress_time_and_wal"),
    ("log_and_random", "stress_log_and_random"),
)

DEFAULT_TIMEOUT_SECONDS = 900


def write_changed(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def run_step(name, command, cwd, log_dir, timeout_seconds):
    cwd.mkdir(parents=True, exist_ok=True)
    log_dir.mkdir(parents=True, exist_ok=True)
    log_path = log_dir / (name + ".log")
    start = time.monotonic()
    print("=== [STRESS] Running module: {} ===".format(name), flush=True)
    try:
        completed = subprocess.run(
            command,
            cwd=str(cwd),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout_seconds,
        )
        duration = round(time.monotonic() - start, 3)
        output_bytes = completed.stdout or b""
        log_path.write_bytes(output_bytes)
        text = output_bytes.decode("utf-8", errors="replace")
        if text:
            tail = text[-4096:] if completed.returncode != 0 else text[-1536:]
            print(tail.rstrip(), flush=True)
        passed = completed.returncode == 0
        print(
            "=== [STRESS] Module {} {} ({:.3f}s, exit={}) ===".format(
                name, "PASSED" if passed else "FAILED", duration, completed.returncode
            ),
            flush=True,
        )
        return {
            "name": name,
            "status": "passed" if passed else "failed",
            "exit_code": completed.returncode,
            "seconds": duration,
            "log": str(log_path.name),
        }
    except subprocess.TimeoutExpired as exc:
        duration = round(time.monotonic() - start, 3)
        output_bytes = (exc.stdout or b"") + b"\n[TIMEOUT]\n"
        log_path.write_bytes(output_bytes)
        print("=== [STRESS] Module {} TIMED OUT ({:.3f}s) ===".format(name, duration), file=sys.stderr, flush=True)
        return {
            "name": name,
            "status": "failed",
            "exit_code": -1,
            "seconds": duration,
            "error": "timeout after {}s".format(timeout_seconds),
            "log": str(log_path.name),
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stress-bin", type=Path, required=True, help="Path to atframe_utils_stress_test executable")
    parser.add_argument("--ac-tool", type=Path, default=None, help="Optional path to ac_automation_tool executable")
    parser.add_argument(
        "--ac-benchmark", type=Path, default=None, help="Optional path to ac_automation_benchmark executable"
    )
    parser.add_argument("--work-dir", type=Path, required=True, help="Dedicated scratch/output dir under build/")
    parser.add_argument("--upstream-cxx", default="c++", help="C++17 compiler for pinned external corpus generators")
    parser.add_argument("--profile", choices=("quick", "full"), default="full")
    parser.add_argument(
        "--modules",
        default="all",
        help="Comma-separated list of modules to run, or 'all'",
    )
    parser.add_argument("--timeout", type=int, default=DEFAULT_TIMEOUT_SECONDS)
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parents[1]
    work_dir = args.work_dir.resolve()
    if work_dir == repo_root or (
        work_dir.is_relative_to(repo_root) and not work_dir.relative_to(repo_root).parts[0].startswith("build")
    ):
        parser.error("--work-dir must be a dedicated build directory outside source directories")
    work_dir.mkdir(parents=True, exist_ok=True)
    log_dir = work_dir / "logs"

    stress_bin = args.stress_bin.resolve(strict=True)
    selected = None if args.modules.strip() == "all" else {m.strip() for m in args.modules.split(",") if m.strip()}

    def should_run(module_name):
        return selected is None or module_name in selected

    summary = {
        "profile": args.profile,
        "status": "passed",
        "total_seconds": 0.0,
        "modules": [],
    }
    overall_start = time.monotonic()

    # 1. C++ multi-module stress suites (algorithm, memory, concurrency, string_and_config, time_and_wal, log_and_random).
    for module_name, case_group in CPP_STRESS_MODULES:
        if not should_run(module_name):
            continue
        module_wd = work_dir / "cpp" / module_name
        result = run_step(
            module_name,
            [str(stress_bin), "-r", case_group],
            cwd=module_wd,
            log_dir=log_dir,
            timeout_seconds=args.timeout,
        )
        summary["modules"].append(result)
        if result["status"] != "passed":
            summary["status"] = "failed"

    # 2. CLI tool integration stress checks (ac_automation_tool).
    if args.ac_tool is not None and should_run("ac_automation_tool_cli"):
        ac_tool = args.ac_tool.resolve(strict=True)
        tool_script = repo_root / "tools" / "ac_automation" / "test_tool.py"
        tool_scratch = work_dir / "ac_automation_tool_cli"
        result = run_step(
            "ac_automation_tool_cli",
            [sys.executable, str(tool_script), str(ac_tool), str(tool_scratch)],
            cwd=repo_root,
            log_dir=log_dir,
            timeout_seconds=args.timeout,
        )
        summary["modules"].append(result)
        if result["status"] != "passed":
            summary["status"] = "failed"

    # 3. AC automation v2 external corpus, Unicode oracle, and malformed-image fuzz stress.
    if args.ac_benchmark is not None and should_run("ac_automation_v2_corpus"):
        ac_benchmark = args.ac_benchmark.resolve(strict=True)
        corpus_script = repo_root / "ci" / "ac_automation_v2_stress.py"
        corpus_work = work_dir / "ac_automation_v2_corpus"
        result = run_step(
            "ac_automation_v2_corpus",
            [
                sys.executable,
                str(corpus_script),
                "--benchmark",
                str(ac_benchmark),
                "--work-dir",
                str(corpus_work),
                "--upstream-cxx",
                args.upstream_cxx,
                "--profile",
                args.profile,
            ],
            cwd=repo_root,
            log_dir=log_dir,
            timeout_seconds=args.timeout,
        )
        corpus_summary_path = corpus_work / "summary.json"
        if corpus_summary_path.exists():
            try:
                corpus_summary = json.loads(corpus_summary_path.read_text(encoding="utf-8"))
                result["details"] = {
                    "case_count": len(corpus_summary.get("cases", [])),
                    "unicode_records": corpus_summary.get("unicode_records"),
                    "fuzz": corpus_summary.get("fuzz"),
                    "benchmark_source": corpus_summary.get("benchmark_source"),
                }
            except Exception:
                pass
        summary["modules"].append(result)
        if result["status"] != "passed":
            summary["status"] = "failed"

    if not summary["modules"]:
        summary["status"] = "failed"
        summary["error"] = "no stress modules matched --modules=" + args.modules

    summary["total_seconds"] = round(time.monotonic() - overall_start, 3)
    write_changed(work_dir / "summary.json", (json.dumps(summary, indent=2) + "\n").encode("utf-8"))
    return 0 if summary["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
