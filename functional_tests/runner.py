from __future__ import annotations

import os
import shutil
import signal
import socket
import subprocess
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence

DEFAULT_PORT = 42520
# Backward-compatible alias.
PORT = DEFAULT_PORT

# Track active child processes so they can be killed on interruption.
_active_procs_lock = threading.Lock()
_active_procs: set[subprocess.Popen[bytes]] = set()


def _register_proc(proc: subprocess.Popen[bytes]) -> None:
    with _active_procs_lock:
        _active_procs.add(proc)


def _unregister_proc(proc: subprocess.Popen[bytes]) -> None:
    with _active_procs_lock:
        _active_procs.discard(proc)


def kill_active_processes() -> None:
    """Best-effort kill of all tracked child processes (server/client binaries)."""
    with _active_procs_lock:
        procs = list(_active_procs)
    for proc in procs:
        if proc.poll() is not None:
            continue
        _kill_proc(proc)
    for proc in procs:
        try:
            proc.wait(timeout=2.0)
        except Exception:
            pass
        _close_proc_log(proc)


@dataclass
class CommandResult:
    name: str
    cmd: List[str]
    returncode: int
    duration_s: float
    stdout: str
    stderr: str
    timed_out: bool = False

    @property
    def output(self) -> str:
        return self.stdout + self.stderr


@dataclass
class Issue:
    kind: str  # "crash" | "unexpected_log" | "timeout" | "infra"
    message: str
    source: str = ""  # "server" | "client" | "data"


@dataclass
class TestResult:
    name: str
    passed: bool
    issues: List[Issue] = field(default_factory=list)
    details: List[str] = field(default_factory=list)
    duration_s: float = 0.0


def find_gdb() -> Optional[str]:
    return shutil.which("gdb")


def wrap_command_for_backtrace(cmd: List[str], *, pass_signals: Sequence[str] = ("SIGINT", "SIGTERM")) -> List[str]:
    gdb = find_gdb()
    if not gdb:
        return cmd
    gdb_cmd = [gdb, "-q", "--return-child-result", "-batch", "-ex", "set confirm off", "-ex", "set pagination off"]
    for sig in pass_signals:
        gdb_cmd += ["-ex", f"handle {sig} nostop noprint pass"]
    # On normal exit gdb continues to "quit"; on crash it also prints the backtrace.
    gdb_cmd += ["-ex", "run", "-ex", "echo \\n=== WOG BACKTRACE ===\\n", "-ex", "thread apply all bt 30", "-ex", "quit", "--args"]
    gdb_cmd += cmd
    return gdb_cmd


def _send_signal(proc: subprocess.Popen[bytes], sig: int) -> None:
    # When started in a new session/process group, signal the whole group.
    try:
        if os.name != "nt":
            os.killpg(proc.pid, sig)
            return
    except Exception:
        pass
    try:
        proc.send_signal(sig)
    except Exception:
        pass


def _kill_proc(proc: subprocess.Popen[bytes]) -> None:
    try:
        if os.name != "nt":
            os.killpg(proc.pid, signal.SIGKILL)
            return
    except Exception:
        pass
    try:
        proc.kill()
    except Exception:
        pass


def port_in_use(port: int = PORT, host: str = "127.0.0.1") -> bool:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.settimeout(0.5)
        return s.connect_ex((host, port)) == 0


def wait_for_port(port: int, timeout_s: float, proc: subprocess.Popen[bytes]) -> bool:
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        if proc.poll() is not None:
            return False
        if port_in_use(port):
            return True
        time.sleep(0.1)
    return port_in_use(port)


def find_unexpected_logs(text: str, ignore_patterns: Optional[Sequence[str]] = None) -> List[str]:
    """Return log lines considered unexpected.

    The engine marks ERR/ERR_* logs with an ANSI red prefix (\x1b[31m) and
    writes them to stderr. We treat any such marker as unexpected.
    We also flag obvious crash/assertion signatures.

    Lines matching any ignore pattern (substring) are filtered out.
    """
    markers = (
        "\x1b[31m",
        "Segmentation fault",
        "double free or corruption",
        "Assertion `",
        "AddressSanitizer",
        "LeakSanitizer",
        "runtime error:",
    )
    ignores = list(ignore_patterns or [])
    hits: List[str] = []
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        if any(m in line for m in markers):
            # Strip ANSI for readability in reports.
            clean = stripped.replace("\x1b[31m", "").replace("\x1b[0m", "").strip()
            if not clean:
                continue
            if any(pat in clean for pat in ignores):
                continue
            hits.append(clean)
    return hits


def find_crash_issues(name: str, source: str, result: CommandResult) -> List[Issue]:
    issues: List[Issue] = []
    if result.timed_out:
        issues.append(Issue("timeout", f"{source} timed out after {result.duration_s:.1f}s", source))
    rc = result.returncode
    if rc != 0:
        # Negative = killed by signal.
        if rc < 0:
            sig = -rc
            try:
                sig_name = signal.Signals(sig).name
            except Exception:
                sig_name = str(sig)
            issues.append(Issue("crash", f"{source} killed by signal {sig_name} ({sig})", source))
        else:
            issues.append(Issue("crash", f"{source} exited with code {rc}", source))
    for line in find_unexpected_logs(result.output):
        issues.append(Issue("unexpected_log", line, source))
    return issues


def make_env(home: Path, extra: Optional[Dict[str, str]] = None) -> Dict[str, str]:
    env = os.environ.copy()
    env["HOME"] = str(home)
    env["XDG_CONFIG_HOME"] = str(home / ".config")
    env["XDG_DATA_HOME"] = str(home / ".local" / "share")
    # Ensure predictable locale for log parsing; keep PATH etc.
    env.setdefault("LANG", "C")
    env.setdefault("LC_ALL", "C")
    if extra:
        env.update(extra)
    return env


def ensure_client_home(home: Path) -> None:
    (home / ".config" / "wog" / "client").mkdir(parents=True, exist_ok=True)


def start_server(
    server_bin: Path,
    demo_dir: Path,
    home: Path,
    log_file: Path,
    *,
    port: int = DEFAULT_PORT,
    extra_args: Optional[Sequence[str]] = None,
    backtrace: bool = False,
) -> subprocess.Popen[bytes]:
    ensure_client_home(home)
    cmd = [str(server_bin), "-l", "developer", "-i", str(demo_dir), "-o", str(port)]
    if extra_args:
        cmd.extend(extra_args)
    use_gdb = backtrace and find_gdb() is not None
    if use_gdb:
        cmd = wrap_command_for_backtrace(cmd, pass_signals=("SIGINT", "SIGTERM"))
    log_file.parent.mkdir(parents=True, exist_ok=True)
    f = open(log_file, "wb")
    proc = subprocess.Popen(
        cmd,
        stdout=f,
        stderr=subprocess.STDOUT,
        env=make_env(home),
        cwd=str(server_bin.parent),
        start_new_session=True,
    )
    # Stash file handle so we can close it later.
    proc._log_file = f  # type: ignore[attr-defined]
    _register_proc(proc)
    return proc


def stop_server(proc: subprocess.Popen[bytes], timeout_s: float = 5.0) -> int:
    try:
        if proc.poll() is None:
            try:
                _send_signal(proc, signal.SIGINT)
            except ProcessLookupError:
                pass
        try:
            rc = proc.wait(timeout=timeout_s)
        except subprocess.TimeoutExpired:
            _kill_proc(proc)
            try:
                rc = proc.wait(timeout=5.0)
            except Exception:
                rc = -9
        _close_proc_log(proc)
        return rc
    finally:
        _unregister_proc(proc)


def _close_proc_log(proc: subprocess.Popen[bytes]) -> None:
    f = getattr(proc, "_log_file", None)
    if f is not None:
        try:
            f.close()
        except Exception:
            pass


def read_log(path: Path) -> str:
    try:
        return path.read_bytes().decode("utf-8", errors="replace")
    except Exception:
        return ""


def run_client(
    client_bin: Path,
    home: Path,
    log_file: Path,
    *,
    server_ip: str = "127.0.0.1",
    port: int = DEFAULT_PORT,
    user: str = "",
    password: str = "",
    character: str = "",
    headless: bool = True,
    events: Optional[Sequence[str]] = None,
    extra_args: Optional[Sequence[str]] = None,
    timeout_s: float = 30.0,
    backtrace: bool = False,
) -> CommandResult:
    ensure_client_home(home)
    cmd = [str(client_bin), "-l", "developer"]
    if headless:
        cmd.append("-H")
    if events is not None:
        cmd.append("-E")
    if server_ip:
        cmd.extend(["-i", server_ip])
    cmd.extend(["-o", str(port)])
    if user:
        cmd.extend(["-u", user])
    if password:
        cmd.extend(["-p", password])
    if character:
        cmd.extend(["-c", character])
    if extra_args:
        cmd.extend(extra_args)
    if backtrace and find_gdb() is not None:
        cmd = wrap_command_for_backtrace(cmd, pass_signals=("SIGINT", "SIGTERM"))

    log_file.parent.mkdir(parents=True, exist_ok=True)
    stdin_data = None
    if events is not None:
        # Ensure trailing newline and a quit so the client exits cleanly.
        script = "\n".join(events)
        if not script.endswith("\n"):
            script += "\n"
        stdin_data = script.encode("utf-8")

    start = time.time()
    timed_out = False
    proc: Optional[subprocess.Popen[bytes]] = None
    try:
        with open(log_file, "wb") as lf:
            proc = subprocess.Popen(
                cmd,
                stdin=subprocess.PIPE if stdin_data is not None else subprocess.DEVNULL,
                stdout=lf,
                stderr=subprocess.STDOUT,
                env=make_env(home),
                cwd=str(client_bin.parent),
                start_new_session=True,
            )
            _register_proc(proc)
            try:
                proc.communicate(input=stdin_data, timeout=timeout_s)
            except subprocess.TimeoutExpired:
                timed_out = True
                _kill_proc(proc)
                try:
                    proc.communicate(timeout=5.0)
                except Exception:
                    pass
    except BaseException as e:
        # Ensure the client binary is not left running on interruption/error.
        if proc is not None and proc.poll() is None:
            try:
                _kill_proc(proc)
            except Exception:
                pass
            try:
                proc.wait(timeout=5.0)
            except Exception:
                pass
        if isinstance(e, KeyboardInterrupt):
            raise
        duration = time.time() - start
        return CommandResult(
            name="client",
            cmd=cmd,
            returncode=127,
            duration_s=duration,
            stdout="",
            stderr=str(e),
            timed_out=timed_out,
        )
    finally:
        if proc is not None:
            _unregister_proc(proc)

    duration = time.time() - start
    output = read_log(log_file)
    return CommandResult(
        name="client",
        cmd=cmd,
        returncode=proc.returncode if proc.returncode is not None else -1,
        duration_s=duration,
        stdout=output,
        stderr="",
        timed_out=timed_out,
    )


def is_expected_server_shutdown(rc: int) -> bool:
    # After SIGINT handler sets stop flag, server returns 0.
    return rc == 0
