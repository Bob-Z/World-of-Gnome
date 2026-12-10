from __future__ import annotations

import json
import shutil
import subprocess
from dataclasses import dataclass, field
from pathlib import Path
from typing import List, Optional, Sequence
import signal
import time

from .discovery import DemoInfo
from .runner import (
    CommandResult,
    Issue,
    TestResult,
    find_unexpected_logs,
    is_expected_server_shutdown,
    port_in_use,
    read_log,
    run_client,
    start_server,
    stop_server,
    wait_for_port,
    DEFAULT_PORT,
)


@dataclass
class ClientSpec:
    name: str
    user: str = ""
    password: str = ""
    character: str = ""
    headless: bool = True
    # Commands fed to -E (stdin). None means no -E / no stdin script.
    events: Optional[List[str]] = None
    extra_args: List[str] = field(default_factory=list)
    timeout_s: float = 30.0


@dataclass
class DemoScenario:
    name: str
    demo: DemoInfo
    clients: List[ClientSpec] = field(default_factory=list)
    server_timeout_s: float = 15.0


def build_default_events(character: str = "") -> List[str]:
    """Default -E script: wait for UI, submit login, wait for load, quit.

    When a character is preselected (-c), the client goes straight to PLAY
    after login OK. We give it time to load map/scripts/assets.
    """
    events = [
        "wait 1000",
        "key_down Return",
        "wait 200",
        "key_up Return",
        "wait 5000",
    ]
    if character:
        # A few extra ticks to let map/scripts settle.
        events += [
            "wait 2000",
        ]
    events += [
        "quit",
    ]
    return events


def load_event_file(path: Path) -> Optional[List[str]]:
    """Load a -E event script from a file.

    Returns a list of lines (including comments/blanks stripped of trailing
    newlines) suitable for ClientSpec.events, or None if the file does not
    exist.
    """
    if not path.is_file():
        return None
    lines: List[str] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.rstrip()
        if not line:
            continue
        lines.append(line)
    return lines if lines else None


def find_character_event_file(demo_name: str, user: str, character: str) -> Optional[Path]:
    """Return the generated functional-test event file for a character, if any."""
    base = Path(__file__).resolve().parent / "events" / demo_name
    candidate = base / f"{user}_{character}.events"
    if candidate.is_file():
        return candidate
    return None


def build_scenarios(
    demos: Sequence[DemoInfo],
    *,
    headless: bool = True,
    all_characters: bool = False,
    client_timeout_s: float = 30.0,
    server_timeout_s: float = 15.0,
) -> List[DemoScenario]:
    scenarios: List[DemoScenario] = []
    for demo in demos:
        specs: List[ClientSpec] = []
        if all_characters:
            chars = demo.all_playable_characters()
        else:
            first = demo.first_playable_character()
            chars = [first] if first else []

        if not chars:
            # No playable character; still run a server-start-only scenario.
            scenarios.append(
                DemoScenario(
                    name=f"{demo.name}/server-start",
                    demo=demo,
                    clients=[],
                    server_timeout_s=server_timeout_s,
                )
            )
            continue

        # Group by user so we can launch multiple clients (one per user/char)
        # but keep it bounded. Default: one client per demo (first playable).
        # all_characters: one client per character (may be multiple).
        for (user, password, char_id) in chars:
            event_file = find_character_event_file(demo.name, user, char_id)
            events = load_event_file(event_file) if event_file else None
            timeout_s = client_timeout_s
            if events is not None:
                # Generated playthrough scripts are longer than the default smoke test.
                # Some demos (e.g. demo09) have characters with many actions.
                timeout_s = max(client_timeout_s, 300.0)
            else:
                events = build_default_events(char_id)
            specs.append(
                ClientSpec(
                    name=f"{user}/{char_id}",
                    user=user,
                    password=password,
                    character=char_id,
                    headless=headless,
                    events=events,
                    timeout_s=timeout_s,
                )
            )

        scenarios.append(
            DemoScenario(
                name=f"{demo.name}/functional",
                demo=demo,
                clients=specs,
                server_timeout_s=server_timeout_s,
            )
        )
    return scenarios


def run_data_validation(demo: DemoInfo, *, luac: Optional[str] = None) -> TestResult:
    """Validate every JSON and LUA data file in the demo.

    This directly satisfies the goal of testing each data file (JSON and LUA).
    """
    issues: List[Issue] = []
    details: List[str] = []

    for path in demo.json_files:
        rel = path.relative_to(demo.path)
        try:
            json.loads(path.read_text(encoding="utf-8"))
            details.append(f"OK  json {rel}")
        except Exception as e:
            issues.append(Issue("unexpected_log", f"Invalid JSON: {rel}: {e}", "data"))
            details.append(f"ERR json {rel}: {e}")

    for path in demo.lua_files:
        rel = path.relative_to(demo.path)
        if not luac:
            # No luac available: do a basic load attempt via python not possible;
            # mark as skipped-but-present.
            details.append(f"SKIP lua {rel} (no luac found)")
            continue
        # Syntax check only (-p). Use luac; lua5.5 ships as 'luac' too.
        try:
            proc = subprocess.run(
                [luac, "-p", str(path)],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                timeout=10.0,
            )
        except Exception as e:
            issues.append(Issue("unexpected_log", f"Lua check failed to run for {rel}: {e}", "data"))
            details.append(f"ERR lua {rel}: {e}")
            continue
        if proc.returncode != 0:
            err = proc.stderr.decode("utf-8", errors="replace").strip()
            issues.append(Issue("unexpected_log", f"Invalid Lua: {rel}: {err}", "data"))
            details.append(f"ERR lua {rel}: {err}")
        else:
            details.append(f"OK  lua {rel}")

    passed = len(issues) == 0
    return TestResult(name=f"{demo.name}/data-files", passed=passed, issues=issues, details=details)


def run_functional_scenario(
    scenario: DemoScenario,
    *,
    server_bin: Path,
    client_bin: Path,
    work_dir: Path,
    port: int = DEFAULT_PORT,
    ignore_log_patterns: Optional[Sequence[str]] = None,
    backtrace: bool = False,
) -> TestResult:
    name = scenario.name
    issues: List[Issue] = []
    details: List[str] = []
    start_time = time.time()

    # Guard: port must be free.
    if port_in_use(port):
        issues.append(Issue("infra", f"Port {port} is already in use; cannot start server", "server"))
        return TestResult(name=name, passed=False, issues=issues, details=details)

    demo = scenario.demo
    # Copy demo data to a temp working copy so functional tests never mutate
    # the source data/demo* directory.
    demo_work = work_dir / "demo-data"
    if demo_work.exists():
        shutil.rmtree(demo_work)
    try:
        shutil.copytree(demo.path, demo_work)
    except Exception as e:
        issues.append(Issue("infra", f"Failed to copy demo data to {demo_work}: {e}", "runner"))
        return TestResult(name=name, passed=False, issues=issues, details=details, duration_s=time.time() - start_time)
    details.append(f"demo data copied to {demo_work}")

    server_home = work_dir / "server-home"
    server_home.mkdir(parents=True, exist_ok=True)
    server_log = work_dir / "server.log"

    server_proc = start_server(server_bin, demo_work, server_home, server_log, port=port, backtrace=backtrace)
    try:
        ready = wait_for_port(port, scenario.server_timeout_s, server_proc)
        if not ready:
            # Maybe it exited early or never bound.
            if server_proc.poll() is not None:
                rc_early = server_proc.returncode
                if rc_early is not None and rc_early != 0:
                    issues.append(Issue("crash", f"Server exited early with code {rc_early}", "server"))
                else:
                    issues.append(Issue("infra", "Server exited before opening the port", "server"))
            else:
                issues.append(Issue("timeout", f"Server did not open port {port} within {scenario.server_timeout_s}s", "server"))
            # Collect logs.
            stop_server(server_proc)
            server_out = read_log(server_log)
            for line in find_unexpected_logs(server_out, ignore_log_patterns):
                issues.append(Issue("unexpected_log", line, "server"))
            details.append(f"server log: {server_log}")
            return TestResult(name=name, passed=False, issues=issues, details=details, duration_s=time.time()-start_time)

        details.append(f"server ready on port {port}")

        # Run clients sequentially (same server). Multiple clients are supported.
        for idx, spec in enumerate(scenario.clients):
            client_home = work_dir / f"client-{idx}-{spec.name.replace('/', '_')}"
            client_home.mkdir(parents=True, exist_ok=True)
            client_log = work_dir / f"client-{idx}.log"
            details.append(f"running client {spec.name} (user={spec.user} char={spec.character} headless={spec.headless})")
            result = run_client(
                client_bin,
                client_home,
                client_log,
                port=port,
                user=spec.user,
                password=spec.password,
                character=spec.character,
                headless=spec.headless,
                events=spec.events,
                extra_args=spec.extra_args,
                timeout_s=spec.timeout_s,
                backtrace=backtrace,
            )
            details.append(f"client {spec.name} rc={result.returncode} duration={result.duration_s:.1f}s log={client_log}")
            # Evaluate
            if result.timed_out:
                issues.append(Issue("timeout", f"Client {spec.name} timed out after {result.timeout_s}s", "client"))
            if result.returncode != 0:
                rc = result.returncode
                if rc < 0:
                    sig = -rc
                    try:
                        sig_name = signal.Signals(sig).name
                    except Exception:
                        sig_name = str(sig)
                    issues.append(Issue("crash", f"Client {spec.name} killed by signal {sig_name} ({sig})", "client"))
                else:
                    issues.append(Issue("crash", f"Client {spec.name} exited with code {rc}", "client"))
            for line in find_unexpected_logs(result.stdout, ignore_log_patterns):
                issues.append(Issue("unexpected_log", f"[{spec.name}] {line}", "client"))

    finally:
        # Always stop server.
        if server_proc.poll() is None:
            rc = stop_server(server_proc)
        else:
            rc = server_proc.returncode if server_proc.returncode is not None else -1
            _close_proc_log_safe(server_proc)
        details.append(f"server exit rc={rc}")
        server_out = read_log(server_log)
        # Server SIGINT-clean exit should be 0. Anything else is a crash.
        if not is_expected_server_shutdown(rc):
            # If we killed it due to timeout, rc may be -9; treat as issue.
            if rc < 0:
                sig = -rc
                try:
                    sig_name = signal.Signals(sig).name
                except Exception:
                    sig_name = str(sig)
                issues.append(Issue("crash", f"Server killed by signal {sig_name} ({sig})", "server"))
            else:
                issues.append(Issue("crash", f"Server exited with code {rc}", "server"))
        for line in find_unexpected_logs(server_out, ignore_log_patterns):
            issues.append(Issue("unexpected_log", line, "server"))
        details.append(f"server log: {server_log}")

    duration = time.time() - start_time
    return TestResult(name=name, passed=(len(issues) == 0), issues=issues, details=details, duration_s=duration)


def _close_proc_log_safe(proc: object) -> None:
    f = getattr(proc, "_log_file", None)
    if f is not None:
        try:
            f.close()
        except Exception:
            pass
