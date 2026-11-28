# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""The saves from the launcher: backups, restores and imports, done by the game itself (`Caravan4URecomp.exe --saves ...`,
windows/save_cli.h), so there is one only code that touches them: the same as the in-game menu's. No widgets here."""

import os
import subprocess

# what the program answers when it refuses (save_cli.h) -> (English, Spanish)
_WHY = {
    "unsupported": ("This version of the game cannot do this from the launcher. Update the whole program.",
                    "Esta versión del juego no puede hacerlo desde el launcher. Actualiza el programa completo."),
    "no-program": ("Caravan4URecomp.exe is not next to the launcher.", "No está Caravan4URecomp.exe junto al launcher."),
    "no-user-folder": ("There is no user folder yet: start the game once.", "Todavía no hay carpeta de usuario: abre el juego una vez."),
    "game-open": ("Close the game first.", "Cierra el juego primero."),
    "save-cut-short": ("A save that was cut short could not be put back yet. Close what may be using your saves and try again.",
                       "Todavía no se pudo reponer una partida cortada al guardar. Cierra lo que esté usando tus partidas y reintenta."),
    "restore-unfinished": ("A restore is half done. Open the game so it can finish it.", "Hay una restauración a medias. Abre el juego para que la termine."),
    "There are no saves yet.": ("There are no saves yet.", "Todavía no hay partidas."),
    "The saves changed while they were being copied. Try again.": ("The saves changed while they were being copied. Try again.",
                                                                  "Las partidas cambiaron mientras se copiaban. Inténtalo otra vez."),
    "The backup could not be finished (is the disk full?).": ("The backup could not be finished (is the disk full?).",
                                                             "No se pudo terminar la copia (¿disco lleno?)."),
    "not-restorable": ("That backup cannot be restored: it is not there, it is empty or it is not whole.",
                       "Esa copia no se puede restaurar: no está, está vacía o incompleta."),
    "waiting-to-be-restored": ("That backup is waiting to be restored. Cancel the restore first.",
                               "Esa copia está esperando para restaurarse. Cancela antes la restauración."),
    "not-deleted": ("The backup could not be deleted.", "No se pudo borrar la copia."),
    "not-cancelled": ("It could not be cancelled.", "No se pudo cancelar."),
    "not-a-folder": ("That folder is not there.", "Esa carpeta no existe."),
    "no-system": ("That save has no \"system\" file beside it, so the game would ignore it.",
                  "A esa partida le falta el archivo \"system\": el juego la ignoraría."),
    "no-extra": ("Make your hunter and save once first.", "Crea tu cazador y guarda una vez primero."),
    "incomplete": ("Some of the guild card and quest files are missing.", "Faltan archivos de tarjetas y misiones."),
    "set-not-found": ("The folder changed since it was searched. Search it again.", "La carpeta cambió desde la búsqueda. Búscala otra vez."),
    "timeout": ("The game did not answer.", "El juego no respondió."),
}


def why(code, spanish):
    en, es = _WHY.get(code, (code, code))
    return es if spanish else en


def parse(output):
    """(ok, text, rows) from the program's output; (False, "unsupported", []) when it does not speak this."""
    lines = [line.rstrip("\r").split("|") for line in output.split("\n") if line.startswith("c4u|")]
    if not lines or lines[-1][1:2] not in (["ok"], ["error"]):
        return False, "unsupported", []
    last = lines[-1]
    return last[1] == "ok", "|".join(last[2:]), [line[1:] for line in lines[:-1]]


def run(base_dir, exe, *args, timeout=600):
    if not os.path.isfile(exe):
        return False, "no-program", []
    try:
        # (stderr is thrown away, not left out: a program with no error output takes itself for double-clicked)
        done = subprocess.run([exe, "--saves", *args], cwd=base_dir, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=timeout,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except subprocess.TimeoutExpired:
        return False, "timeout", []
    except OSError as e:
        return False, str(e), []
    return parse(done.stdout.decode("utf-8", errors="replace"))


def status_from(rows):
    out = {"files": 0, "bytes": 0, "pending": "", "import_pending": False, "backups": []}
    for row in rows:
        if row[0] == "info" and len(row) >= 3:
            out["files"], out["bytes"] = int(row[1]), int(row[2])
        elif row[0] == "pending" and len(row) >= 2:
            out["pending"] = row[1]
        elif row[0] == "importpending":
            out["import_pending"] = True
        elif row[0] == "backup" and len(row) >= 5:
            out["backups"].append({"name": row[1], "stamp": row[2], "label": row[3], "bytes": int(row[4])})
    return out


def sets_from(rows):
    """(files of a save's name with another size, the search was cut short, [{kind, why, day, files, folder}])."""
    odd, cut, sets = 0, False, []
    for row in rows:
        if row[0] == "scan" and len(row) >= 3:
            odd, cut = int(row[1]), row[2] == "1"
        elif row[0] == "set" and len(row) >= 6:
            sets.append({"kind": row[1], "why": row[2], "day": row[3], "files": row[4], "folder": "|".join(row[5:])})
    return odd, cut, sets


def date_of(stamp):
    """"20261127-163000" -> "2026-11-27 16:30" (a folder the player made keeps its own name)."""
    if len(stamp) == 19 and stamp[4] == "-" and stamp[13] == ":":  # as the program gives it: without the seconds
        return stamp[:16]
    if len(stamp) >= 15 and stamp[8] == "-" and (stamp[:8] + stamp[9:15]).isdigit():
        return f"{stamp[:4]}-{stamp[4:6]}-{stamp[6:8]} {stamp[9:11]}:{stamp[11:13]}"
    return stamp
