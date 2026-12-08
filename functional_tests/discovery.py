from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path
from typing import List, Optional


@dataclass
class DemoInfo:
    name: str
    path: Path
    json_files: List[Path] = field(default_factory=list)
    lua_files: List[Path] = field(default_factory=list)
    users: List[str] = field(default_factory=list)

    def credentials(self) -> List[tuple[str, str]]:
        """Return (user, password) pairs discovered from passwd/."""
        creds: List[tuple[str, str]] = []
        passwd_dir = self.path / "passwd"
        if not passwd_dir.is_dir():
            return creds
        for entry in sorted(passwd_dir.iterdir()):
            if not entry.is_file():
                continue
            password = _read_password(entry)
            if password is not None:
                creds.append((entry.name, password))
        return creds

    def characters_for_user(self, user: str) -> List[str]:
        """Return character IDs listed for a user, filtered to existing character files."""
        user_file = self.path / "user" / user
        if not user_file.is_file():
            return []
        try:
            data = json.loads(user_file.read_text(encoding="utf-8"))
        except Exception:
            return []
        chars = data.get("character_list", [])
        if not isinstance(chars, list):
            return []
        result: List[str] = []
        for char_id in chars:
            if not isinstance(char_id, str):
                continue
            if (self.path / "character" / char_id).is_file():
                result.append(char_id)
        return result

    def first_playable_character(self) -> Optional[tuple[str, str, str]]:
        """Return (user, password, character_id) for the first playable character."""
        for user, password in self.credentials():
            chars = self.characters_for_user(user)
            if chars:
                return (user, password, chars[0])
        # Fallback: any character file with any credential
        creds = self.credentials()
        char_dir = self.path / "character"
        if creds and char_dir.is_dir():
            chars = sorted(p.name for p in char_dir.iterdir() if p.is_file())
            if chars:
                user, password = creds[0]
                return (user, password, chars[0])
        return None

    def all_playable_characters(self) -> List[tuple[str, str, str]]:
        """Return all (user, password, character_id) tuples."""
        result: List[tuple[str, str, str]] = []
        seen: set[str] = set()
        for user, password in self.credentials():
            for char_id in self.characters_for_user(user):
                key = f"{user}:{char_id}"
                if key in seen:
                    continue
                seen.add(key)
                result.append((user, password, char_id))
        return result


def _read_password(path: Path) -> Optional[str]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except Exception:
        # Some demos may store plain text; fall back to filename-as-password is not safe.
        return None
    pw = data.get("password")
    if isinstance(pw, str):
        return pw
    return None


def discover_demos(data_dir: Path, only: Optional[List[str]] = None) -> List[DemoInfo]:
    demos: List[DemoInfo] = []
    if not data_dir.is_dir():
        return demos
    for entry in sorted(data_dir.iterdir()):
        if not entry.is_dir():
            continue
        if not entry.name.startswith("demo"):
            continue
        if only and entry.name not in only:
            continue
        demos.append(_scan_demo(entry))
    return demos


_BINARY_SUFFIXES = {
    ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tga", ".webp",
    ".ttf", ".otf", ".woff", ".woff2",
    ".wav", ".ogg", ".mp3", ".flac",
    ".xz", ".gz", ".zip", ".bz2",
    ".pyc", ".o", ".so",
}


def _is_probably_json(path: Path) -> bool:
    # Heuristic: extensionless/unknown data files in WOG demos are JSON.
    try:
        with path.open("rb") as f:
            chunk = f.read(256)
    except Exception:
        return False
    # Skip binary-looking files.
    if b"\x00" in chunk:
        return False
    stripped = chunk.lstrip(b" \t\r\n\xef\xbb\xbf")
    return stripped.startswith(b"{") or stripped.startswith(b"[")


def _scan_demo(path: Path) -> DemoInfo:
    json_files = []
    lua_files = []
    for p in sorted(path.rglob("*")):
        if not p.is_file():
            continue
        suffix = p.suffix.lower()
        if suffix == ".lua":
            lua_files.append(p)
        elif suffix == ".json":
            json_files.append(p)
        elif suffix in _BINARY_SUFFIXES:
            continue
        elif suffix == ".txt":
            # credits.txt etc are not JSON/LUA data files.
            continue
        else:
            # Extensionless files (common for WOG data) or unknown text:
            # include if they look like JSON.
            if _is_probably_json(p):
                json_files.append(p)
    users = []
    user_dir = path / "user"
    if user_dir.is_dir():
        users = sorted(p.name for p in user_dir.iterdir() if p.is_file())
    return DemoInfo(name=path.name, path=path, json_files=json_files, lua_files=lua_files, users=users)

