from __future__ import annotations

import argparse
import shutil
import signal
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import List, Optional

from .discovery import discover_demos
from .runner import DEFAULT_PORT, kill_active_processes, port_in_use
from .scenarios import build_scenarios, run_data_validation, run_functional_scenario


def _default_luac() -> Optional[str]:
    for name in ("luac5.5", "luac5.4", "luac5.3", "luac"):
        p = shutil.which(name)
        if p:
            return p
    return None


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="functional_tests",
        description=(
            "Functional test framework for World-of-Gnome. "
            "Runs wog_server + wog_client(s) against demo data and checks for "
            "crashes or unexpected logs."
        ),
    )
    p.add_argument("--data-dir", default="data", help="Directory containing demoNN folders (default: data)")
    p.add_argument("--build-dir", default="build", help="CMake build directory (default: build)")
    p.add_argument("--server", default=None, help="Path to wog_server binary")
    p.add_argument("--client", default=None, help="Path to wog_client binary")
    p.add_argument("--demo", action="append", default=[], help="Demo name to test (repeatable). Default: all demos")
    p.add_argument("--no-headless", action="store_true", help="Run clients without -H (requires a display)")
    p.add_argument("--all-characters", action="store_true", help="Test every playable character, not just the first per demo")
    p.add_argument("--client-timeout", type=float, default=30.0, help="Timeout per client run in seconds (default: 30)")
    p.add_argument("--server-timeout", type=float, default=15.0, help="Timeout waiting for server readiness in seconds (default: 15)")
    p.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"Base server port (default: {DEFAULT_PORT}). Each parallel job uses base+index")
    p.add_argument("--jobs", "-j", type=int, default=1, help="Number of functional scenarios to run in parallel (default: 1)")
    p.add_argument("--skip-functional", action="store_true", help="Skip server/client functional runs")
    p.add_argument("--skip-data", action="store_true", help="Skip per-file JSON/Lua data validation")
    p.add_argument("--luac", default=None, help="Path to luac for Lua syntax checks (default: auto-detect)")
    p.add_argument("--work-dir", default=None, help="Directory to store logs/artifacts (default: temp dir)")
    p.add_argument("--keep-work-dir", action="store_true", help="Do not delete temp work dir on success/failure")
    p.add_argument("--list", action="store_true", help="List discovered demos/scenarios and exit")
    p.add_argument("--fail-fast", action="store_true", help="Stop on first failure")
    p.add_argument("--ignore-log", action="append", default=[], help="Substring pattern for log lines to ignore (repeatable)")
    p.add_argument("--backtrace", action="store_true", help="Run binaries under gdb batch to capture a backtrace on crash (requires gdb)")
    p.add_argument("-v", "--verbose", action="store_true", help="Verbose output")
    return p


def main(argv: Optional[List[str]] = None) -> int:
    def _on_signal(signum: int, frame: object) -> None:
        kill_active_processes()
        raise SystemExit(128 + signum)

    for sig in (signal.SIGINT, signal.SIGTERM):
        try:
            signal.signal(sig, _on_signal)
        except Exception:
            pass

    args = build_parser().parse_args(argv)

    repo = Path.cwd()
    data_dir = (repo / args.data_dir).resolve()
    build_dir = (repo / args.build_dir).resolve()
    server_bin = Path(args.server).resolve() if args.server else build_dir / "server" / "bin" / "wog_server"
    client_bin = Path(args.client).resolve() if args.client else build_dir / "client" / "bin" / "wog_client"
    luac = args.luac or _default_luac()
    only = args.demo or None
    jobs = max(1, args.jobs)

    demos = discover_demos(data_dir, only=only)
    if not demos:
        print(f"No demos found in {data_dir}", file=sys.stderr)
        return 2

    scenarios = build_scenarios(
        demos,
        headless=not args.no_headless,
        all_characters=args.all_characters,
        client_timeout_s=args.client_timeout,
        server_timeout_s=args.server_timeout,
    )

    if args.list:
        for demo in demos:
            print(f"{demo.name}: {len(demo.json_files)} json, {len(demo.lua_files)} lua, users={demo.users}")
            for (u, _p, c) in demo.all_playable_characters():
                print(f"  playable: user={u} character={c}")
        print("-- scenarios --")
        for sc in scenarios:
            print(f"{sc.name} ({len(sc.clients)} client(s))")
            for c in sc.clients:
                print(f"  - {c.name} user={c.user} char={c.character} headless={c.headless}")
        return 0

    # Preflight checks for functional runs.
    if not args.skip_functional:
        missing = []
        if not server_bin.exists():
            missing.append(f"server binary not found: {server_bin}")
        if not client_bin.exists():
            missing.append(f"client binary not found: {client_bin}")
        if missing:
            for m in missing:
                print(m, file=sys.stderr)
            return 2
        # Check the port range we intend to use.
        ports_needed = [args.port + i for i in range(min(jobs, max(1, len(scenarios))))]
        busy = [p for p in ports_needed if port_in_use(p)]
        if busy:
            print(f"Port(s) already in use: {busy}. Stop the existing server(s) or choose a different --port.", file=sys.stderr)
            return 2

    if args.work_dir:
        work_root = Path(args.work_dir).resolve()
        work_root.mkdir(parents=True, exist_ok=True)
        cleanup_work = False
    else:
        work_root = Path(tempfile.mkdtemp(prefix="wog-functional-"))
        cleanup_work = not args.keep_work_dir

    print(f"Work dir: {work_root}")
    print(f"Demos: {', '.join(d.name for d in demos)}")
    print(f"Headless: {not args.no_headless}")
    print(f"Jobs: {jobs}")
    print(f"Base port: {args.port}")
    if not args.skip_data:
        print(f"Lua syntax checker: {luac or '(none found, lua syntax check will be skipped)'}")
    print()

    results = []
    failures = 0
    started = time.time()

    def record(result):
        nonlocal failures
        results.append(result)
        status = "PASS" if result.passed else "FAIL"
        print(f"[{status}] {result.name} ({result.duration_s:.1f}s)")
        if not result.passed:
            failures += 1
            for issue in result.issues:
                print(f"  - {issue.kind} ({issue.source}): {issue.message}")
        if args.verbose:
            for d in result.details:
                print(f"  . {d}")

    # 1) Data validation (per demo)
    if not args.skip_data:
        for demo in demos:
            t0 = time.time()
            res = run_data_validation(demo, luac=luac)
            res.duration_s = time.time() - t0
            record(res)
            if args.fail_fast and not res.passed:
                break

    # 2) Functional scenarios
    if not args.skip_functional and not (args.fail_fast and failures):
        def run_one(index: int, sc):
            sc_work = work_root / sc.name.replace("/", "_")
            sc_work.mkdir(parents=True, exist_ok=True)
            port = args.port + (index % jobs)
            # When running in parallel, each job needs a distinct port.
            # We assign by slot index; the caller ensures slot uniqueness.
            return run_functional_scenario(
                sc,
                server_bin=server_bin,
                client_bin=client_bin,
                work_dir=sc_work,
                port=port,
                ignore_log_patterns=args.ignore_log,
                backtrace=args.backtrace,
            )

        if jobs <= 1 or len(scenarios) <= 1:
            for i, sc in enumerate(scenarios):
                res = run_one(0, sc)
                record(res)
                if args.fail_fast and not res.passed:
                    break
        else:
            # Parallel execution in batches of `jobs`. Each slot in a batch gets
            # its own port (base_port + slot) so servers do not collide.
            stop = False
            for batch_start in range(0, len(scenarios), jobs):
                batch = list(enumerate(scenarios[batch_start:batch_start + jobs], start=batch_start))
                with ThreadPoolExecutor(max_workers=len(batch)) as ex:
                    future_map = {}
                    for slot, (sc_index, sc) in enumerate(batch):
                        port = args.port + slot
                        fut = ex.submit(
                            run_functional_scenario,
                            sc,
                            server_bin=server_bin,
                            client_bin=client_bin,
                            work_dir=work_root / sc.name.replace("/", "_"),
                            port=port,
                            ignore_log_patterns=args.ignore_log,
                            backtrace=args.backtrace,
                        )
                        future_map[fut] = sc
                    for fut in as_completed(future_map):
                        sc = future_map[fut]
                        try:
                            res = fut.result()
                        except Exception as e:
                            from .runner import TestResult, Issue
                            res = TestResult(name=sc.name, passed=False, issues=[Issue("infra", f"runner exception: {e}", "runner")])
                        record(res)
                        if args.fail_fast and not res.passed:
                            stop = True
                if stop:
                    break

    total = len(results)
    passed = sum(1 for r in results if r.passed)
    failed = total - passed
    duration = time.time() - started

    print()
    print(f"Results: {passed}/{total} passed, {failed} failed ({duration:.1f}s)")
    print(f"Logs: {work_root}")

    if failed:
        print("Failures:")
        for r in results:
            if r.passed:
                continue
            print(f"  {r.name}")
            for issue in r.issues:
                print(f"    - {issue.kind} ({issue.source}): {issue.message}")

    # Cleanup temp work dir only if no failures and not requested to keep.
    if cleanup_work and failed == 0:
        shutil.rmtree(work_root, ignore_errors=True)
        print("(work dir removed; use --keep-work-dir to keep logs)")

    return 0 if failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
