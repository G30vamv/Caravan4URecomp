# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""The diagnostic report: one .zip with the logs, the settings and what the PC is, to send when asking for help. It is only made
when the player asks, and nothing sends it anywhere.

Never inside: saves, game files, textures, mods. Taken out of every text: the Windows user and PC names, folder paths, the
nickname, other players' names and chat, IP and MAC addresses and room passwords."""

import os
import platform
import re
import time
import zipfile

LOG_LIMIT = 4 * 1024 * 1024  # the end of a longer file is kept

# settings whose value says who or where: only whether they are set
_PRIVATE_KEYS = ("nick", "join_address", "lobby", "game", "code", "user", "backup_dir")
# arguments of `options` followed by something private
_PRIVATE_ARGS = ("--nick", "--room-password", "--room-join", "--join", "--user", "--code", "--host-password")


class Scrubber:
    def __init__(self, folders=(), names=()):
        """`folders`: [(path, what to write instead)]; `names`: [(word, what to write instead)]."""
        self.folders = []
        for path, label in folders:
            if path and len(path) > 3:
                variants = {path, path.replace("\\", "/"), path.replace("/", "\\")}
                self.folders += [(v.rstrip("\\/"), label) for v in variants]
        self.folders.sort(key=lambda item: len(item[0]), reverse=True)  # the longest first: a folder inside another
        self.names = [(word, label) for word, label in names if word and len(word) >= 3]

    def line(self, text):
        # other players: their names, what they wrote and where they come from
        if re.search(r"\bNetwork\.Room:", text) and "open on UDP port" not in text:
            return re.sub(r"(Network\.Room:).*", r"\1 (room event, hidden)", text)
        text = re.sub(r"(room: members:).*", r"\1 (hidden)", text)
        text = re.sub(r"(\b(?:joining|joined) \S+) as .*", r"\1 as <nick>", text)
        text = re.sub(r"(bad --nick:).*", r"\1 <nick>", text)
        text = re.sub(r"(--(?:nick|room-password|room-join|join|host-password)[ =])(\"[^\"]*\"|\S+)", r"\1<hidden>", text)
        for path, label in self.folders:
            text = re.sub(re.escape(path), lambda _m, s=label: s, text, flags=re.IGNORECASE)
        text = re.sub(r"([A-Za-z]:[\\/]+Users[\\/]+)[^\\/\r\n\"']+", r"\1<user>", text, flags=re.IGNORECASE)
        for word, label in self.names:
            text = re.sub(r"(?<![A-Za-z0-9])" + re.escape(word) + r"(?![A-Za-z0-9])", lambda _m, s=label: s, text, flags=re.IGNORECASE)
        text = re.sub(r"\b(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}\b", "<mac>", text)

        def ip(match):
            value = match.group(0)
            parts = [int(p) for p in value.split(".")]
            if any(p > 255 for p in parts) or value in ("127.0.0.1", "0.0.0.0"):
                return value  # (a driver's version number, or this same PC)
            return "<ip>"

        text = re.sub(r"(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?![\d.])", ip, text)
        # IPv6: only the long forms, so that clock times stay
        return re.sub(r"(?<![\w:])(?:[0-9A-Fa-f]{1,4}:){4,7}[0-9A-Fa-f]{1,4}(?![\w:])|(?<![\w:])(?:[0-9A-Fa-f]{1,4}:)+:(?:[0-9A-Fa-f]{1,4}(?::[0-9A-Fa-f]{1,4})*)?",
                      "<ip6>", text)

    def text(self, text):
        return "\n".join(self.line(line) for line in text.replace("\r\n", "\n").split("\n"))


def settings_text(values):
    """The ini's keys and values, without what says who or where the player is."""
    out = []
    for key in sorted(values):
        value = values[key]
        if key in _PRIVATE_KEYS:
            note = "(set)" if value else "(empty)"
            if value and key in ("game", "code", "user", "backup_dir"):
                # (what has broken things before: whether it is there, and letters outside plain ASCII in the path)
                note = f"(set; exists: {'yes' if os.path.exists(value) else 'no'}; ascii only: {'yes' if value.isascii() else 'no'}; length: {len(value)})"
            value = note
        elif key == "options":
            words, hide = [], False
            for word in value.split():
                words.append("<hidden>" if hide else word)
                hide = word in _PRIVATE_ARGS
            value = " ".join(words)
        out.append(f"{key} = {value}")
    return "\n".join(out)


def _tail(path):
    with open(path, "rb") as f:
        f.seek(0, os.SEEK_END)
        size = f.tell()
        f.seek(max(0, size - LOG_LIMIT))
        return f.read().decode("utf-8", errors="replace")


def _processor():
    try:
        import winreg

        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
            return winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    except (ImportError, OSError):
        return platform.processor()


def _memory_gb():
    try:
        import ctypes

        class Status(ctypes.Structure):
            _fields_ = [("length", ctypes.c_uint32), ("load", ctypes.c_uint32)] + [(n, ctypes.c_uint64) for n in "abcdefg"]

        status = Status(length=ctypes.sizeof(Status))
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
        return f"{status.a / 2**30:.1f} GB, {status.b / 2**30:.1f} GB free"
    except Exception:
        return "?"


def _measure(folder, wanted=lambda name: True):
    count = size = 0
    for base, _dirs, files in os.walk(folder):
        for name in files:
            if wanted(name):
                try:
                    size += os.path.getsize(os.path.join(base, name))
                    count += 1
                except OSError:
                    pass
    return count, size


def system_text(base_dir, user_dir, version, gpus, screens, extra=()):
    lines = [f"Caravan4URecomp {version}", f"made: {time.strftime('%Y-%m-%d %H:%M')}",
             f"Windows: {platform.release()} ({platform.version()})", f"processor: {_processor()}, {os.cpu_count()} threads",
             f"memory: {_memory_gb()}"]
    lines += [f"graphics card: {name} [{kind}]" for name, kind in gpus] or ["graphics card: Vulkan listed none"]
    lines += [f"screen: {s}" for s in screens]
    lines.append(f"program folder: ascii only: {'yes' if base_dir.isascii() else 'no'}; length: {len(base_dir)}")
    try:
        for entry in sorted(os.scandir(base_dir), key=lambda e: e.name.lower()):
            if entry.is_file() and entry.name.lower().endswith((".exe", ".dll", ".ps1", ".txt")):
                lines.append(f"  file: {entry.name}  {entry.stat().st_size} bytes")
    except OSError as e:
        lines.append(f"  the program folder could not be listed: {e.strerror}")
    count, size = _measure(os.path.join(user_dir, "sdmc"))
    lines.append(f"save area: {count} files, {size} bytes (their contents are not in this report)")
    count, size = _measure(os.path.join(user_dir, "load", "textures"), lambda n: n.lower().endswith(".mh4hdpk"))
    lines.append(f"converted HD packs: {count} ({size} bytes)")
    lines += list(extra)
    return "\n".join(lines)


def build(base_dir, user_dir, values, version, gpus=(), screens=(), extra=(), out_dir=None):
    """Writes the report and returns its path."""
    folders = [(user_dir, "<user-folder>"), (values.get("user", ""), "<user-folder>"), (values.get("game", ""), "<game-folder>"),
               (os.path.dirname(values.get("code", "")), "<code-folder>"), (values.get("backup_dir", ""), "<backups-folder>"),
               (base_dir, "<program-folder>"), (os.environ.get("USERPROFILE", ""), "<home>")]
    names = [(os.environ.get("USERNAME", ""), "<user>"), (os.environ.get("COMPUTERNAME", ""), "<pc>"), (values.get("nick", ""), "<nick>")]
    scrub = Scrubber(folders, names)

    parts = {"system.txt": scrub.text(system_text(base_dir, user_dir, version, gpus, screens, extra)),
             "settings.txt": scrub.text(settings_text(values))}
    logs = [("Caravan4URecomp.log", os.path.join(base_dir, "Caravan4URecomp.log")),
            ("Caravan4URecomp.previous.log", os.path.join(base_dir, "Caravan4URecomp.previous.log")),
            ("update.log", os.path.join(base_dir, "_update", "apply_update.log"))]
    crashes = os.path.join(user_dir, "log")
    try:
        found = sorted((e for e in os.scandir(crashes) if e.name.startswith("crash-") and e.name.endswith(".txt")),
                       key=lambda e: e.stat().st_mtime, reverse=True)
        logs += [(e.name, e.path) for e in found[:3]]
    except OSError:
        pass
    missing = []
    for name, path in logs:
        try:
            parts[name] = scrub.text(_tail(path))
        except OSError:
            missing.append(name)
    parts["README.txt"] = (
        "Caravan4URecomp diagnostic report.\n\n"
        "In it: what the PC is, the program's settings and its logs. Not in it: saves, game files, textures or mods.\n"
        "Windows user and PC names, folders, nicknames, other players' names and chat, IP and MAC addresses and room passwords\n"
        "were taken out automatically. Look through the files before sharing the report: an automatic filter can miss something.\n\n"
        "Not found: " + (", ".join(missing) if missing else "nothing") + "\n")

    out_dir = out_dir or os.path.join(base_dir, "diagnostics")
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, time.strftime("c4u-diagnostic-%Y%m%d-%H%M%S.zip"))
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, text in parts.items():
            z.writestr(name, text)
    return path
