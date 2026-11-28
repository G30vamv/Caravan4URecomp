# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""The Saves page: back up now, the list of backups (restore, delete) and importing saves from a folder. Everything that touches
the saves is done by the game itself (c4u_saves.py); a restore or an import only happens at its next start, after a backup."""

import os

from PySide6.QtCore import Qt
from PySide6.QtWidgets import QHBoxLayout, QSizePolicy, QVBoxLayout, QWidget

import c4u_saves
import qtshim
from c4u_form import CREAM, ERROR, MUTED, WARNING, Well, heading, make_card, new_row, set_tip
from qtshim import Button, Label

_LABELS = {"auto": ("automatic", "automática"), "": ("yours", "tuya"), "before-restore": ("before a restore", "antes de restaurar"),
           "before-import": ("before an import", "antes de importar")}


def _wrapped(text="", color=CREAM, size=10.5):
    label = Label(text, color, size)
    label.setWordWrap(True)
    label.setContentsMargins(6, 0, 6, 0)
    return label


def _clear(layout):
    while layout.count():
        item = layout.takeAt(0)
        widget = item.widget()
        if widget is not None:
            widget.hide()
            widget.deleteLater()
        elif item.layout() is not None:
            _clear(item.layout())


class SavesView:
    def __init__(self, app):
        self.app = app
        self.tr = app.tr
        self.state = None
        self.busy = False
        self.waiting = []  # what was asked for while the game was still answering: done next, never dropped
        self.stale = True
        self._build_mine()
        self._build_found()
        self._build_copies()

    # ---- the blocks ---------------------------------------------------------------------------------------------------------
    def _build_mine(self):
        self.mine, lay = make_card(self.tr("Your saves", "Tus partidas"))
        self.lbl_info = _wrapped()
        lay.addWidget(self.lbl_info)
        self.pending = QVBoxLayout()
        self.pending.setSpacing(2)
        lay.addLayout(self.pending)
        row = QHBoxLayout()
        row.setContentsMargins(6, 6, 6, 0)
        row.setSpacing(8)
        self.btn_backup = Button(self.tr("Back up now", "Copiar ahora"), "gold", self.on_backup, height=32, size=10)
        self.btn_import = Button(self.tr("Import from a folder...", "Importar desde una carpeta..."), "default", self.on_import, height=32, size=10)
        row.addWidget(self.btn_backup)
        row.addWidget(self.btn_import)
        row.addStretch(1)
        lay.addLayout(row)
        row = QHBoxLayout()
        row.setContentsMargins(6, 2, 6, 0)
        self.btn_quests = Button(self.tr("Import event and DLC quests...", "Importar misiones de evento y DLC..."), "default",
                                 self.on_import_quests, height=32, size=10)
        set_tip(self.tr("Choose a folder with quest1 to quest5 (from someone who has them). Only your downloaded quests change.",
                        "Elige una carpeta con quest1 a quest5 (de alguien que las tenga). Solo cambian tus misiones descargadas."),
                self.btn_quests)
        row.addWidget(self.btn_quests)
        row.addStretch(1)
        lay.addLayout(row)
        self.lbl_message = _wrapped("", WARNING, 10)
        self.lbl_message.setVisible(False)
        lay.addWidget(self.lbl_message)
        lay.addSpacing(4)
        lay.addWidget(_wrapped(self.tr("Open a folder:", "Abrir una carpeta:"), MUTED, 9.5))
        row = QHBoxLayout()
        row.setContentsMargins(6, 0, 6, 0)
        row.setSpacing(8)
        app = self.app
        for text, command in (
            (self.tr("Saves", "Partidas"), lambda: app.open_folder_or_tell(app.save_dirs(app.store.values)[0])),
            (self.tr("Cards and quests", "Tarjetas y misiones"), lambda: app.open_folder_or_tell(app.save_dirs(app.store.values)[1])),
            (self.tr("Backups", "Copias"), app.on_open_backups),
        ):
            row.addWidget(Button(text, "default", command, height=30, size=9.5))
        row.addStretch(1)
        lay.addLayout(row)

    def _build_found(self):
        close = Button(self.tr("Close", "Cerrar"), "default", self.close_found, height=24, size=9)
        self.found, lay = make_card(self.tr("Found to import", "Encontrado para importar"), right=(close,))
        self.found_lay = QVBoxLayout()
        self.found_lay.setSpacing(2)
        lay.addLayout(self.found_lay)
        self.found.setVisible(False)

    def _build_copies(self):
        self.copies, lay = make_card(self.tr("Backups", "Copias de seguridad"), self.tr(
            "Restoring happens the next time you start the game, after a backup of the saves as they are then. The 5 newest automatic "
            "backups are kept; yours are never deleted by themselves.",
            "Restaurar se hace la próxima vez que abras el juego, después de copiar las partidas como estén. Se conservan las 5 copias "
            "automáticas más nuevas; las tuyas nunca se borran solas."))
        well = Well()
        self.list_lay = QVBoxLayout(well)
        self.list_lay.setContentsMargins(8, 6, 8, 6)
        self.list_lay.setSpacing(0)
        lay.addWidget(well)
        self.list_lay.addWidget(_wrapped(self.tr("Open this page to see them.", "Abre esta pestaña para verlas."), MUTED, 10))

    # ---- talking to the game --------------------------------------------------------------------------------------------------
    def _call(self, args, then):
        """Asks the game in the background, one thing at a time; `then(ok, text, rows)` runs back here."""
        if self.busy:
            self.waiting.append((args, then))
            return
        self.busy = True
        self._enable()
        app = self.app

        def done(result):
            self.busy = False
            then(*result)
            if self.waiting and not self.busy:
                self._call(*self.waiting.pop(0))
            self._enable()

        app.background(lambda: c4u_saves.run(app.base_dir, app.game_exe, *args), done)

    def _enable(self):
        known = self.state is not None
        self.btn_backup.setEnabled(not self.busy and (not known or self.state["files"] > 0))
        self.btn_import.setEnabled(not self.busy)
        self.btn_quests.setEnabled(not self.busy)

    def say(self, text, error=False):
        self.lbl_message.configure(text_color=ERROR if error else WARNING)
        self.lbl_message.setText(text)
        self.lbl_message.setVisible(bool(text))

    def _refused(self, code):
        self.say(c4u_saves.why(code, self.app.language() == "es"), error=True)

    def mark_stale(self):
        """What the page shows may be old (the game ran, the settings changed)."""
        self.stale = True

    def refresh(self):
        if any(args == ("status",) for args, _then in self.waiting):
            return  # one is already on its way

        def then(ok, text, rows):
            if ok:
                self.stale = False
                self.render(c4u_saves.status_from(rows))
            else:
                self.state = None
                self.lbl_info.setText(c4u_saves.why(text, self.app.language() == "es"))
                _clear(self.list_lay)
                self.list_lay.addWidget(_wrapped(self.tr("The list is not available.", "La lista no está disponible."), MUTED, 10))

        self._call(("status",), then)

    # ---- what is there --------------------------------------------------------------------------------------------------------
    def name_of(self, label):
        en, es = _LABELS.get(label, (label, label))
        return self.tr(en, es)

    def render(self, state):
        self.state = state
        backups = state["backups"]
        if state["files"] == 0:
            info = self.tr("There are no saves yet. They appear when the game saves.", "Todavía no hay partidas. Aparecen cuando el juego guarda.")
        elif not backups:
            info = self.tr(f"Your saves: {state['files']} files. No backups yet.", f"Tus partidas: {state['files']} archivos. Aún no hay copias.")
        else:
            newest = f"{c4u_saves.date_of(backups[0]['stamp'])} ({self.name_of(backups[0]['label'])})"
            info = self.tr(f"Your saves: {state['files']} files. Last backup: {newest}.",
                           f"Tus partidas: {state['files']} archivos. Última copia: {newest}.")
        self.lbl_info.setText(info)

        _clear(self.pending)
        if state["pending"]:
            self._pending_row(self.tr(f"Restore ready: start the game to apply \"{state['pending']}\".",
                                      f"Restauración lista: abre el juego para aplicar «{state['pending']}»."), self.on_cancel_restore)
        if state["import_pending"]:
            self._pending_row(self.tr("Import ready. Start the game to apply it.",
                                      "Importación lista. Abre el juego para aplicarla."), self.on_cancel_import)

        _clear(self.list_lay)
        if not backups:
            self.list_lay.addWidget(_wrapped(self.tr("No backups yet.", "Aún no hay copias."), MUTED, 10))
        for backup in backups:
            self.list_lay.addWidget(self._backup_row(backup, state["pending"]))
        self._enable()

    def _pending_row(self, text, cancel):
        holder = QWidget()
        h = QHBoxLayout(holder)
        h.setContentsMargins(6, 2, 6, 2)
        label = Label("● " + text, WARNING, 10)
        label.setWordWrap(True)
        h.addWidget(label, 1)
        h.addWidget(Button(self.tr("Cancel", "Cancelar"), "default", cancel, height=26, size=9.5))
        self.pending.addWidget(holder)

    def _backup_row(self, backup, pending):
        row, h = new_row(10)
        date = Label(c4u_saves.date_of(backup["stamp"]) or backup["name"], "#fff6e0", 10.5)
        date.setMinimumWidth(128)
        h.addWidget(date)
        kind = Label(self.name_of(backup["label"]), MUTED, 10)
        kind.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
        h.addWidget(kind, 1)
        h.addWidget(Label(f"{backup['bytes'] / 1048576:.1f} MB", MUTED, 10))
        set_tip(backup["name"], date, kind)
        name = backup["name"]
        waiting = name == pending
        restore = Button(self.tr("Waiting", "En espera") if waiting else self.tr("Restore", "Restaurar"), "default",
                         lambda n=name: self.on_restore(n), height=26, size=9.5)
        restore.setEnabled(not waiting)
        h.addWidget(restore)
        remove = Button("✕", "quiet_danger", lambda n=name: self.on_delete(n), height=26, size=9.5)
        remove.setFixedWidth(30)
        remove.setToolTip(self.tr("Delete this backup", "Borrar esta copia"))
        remove.setEnabled(not waiting)
        h.addWidget(remove)
        return row

    # ---- actions ----------------------------------------------------------------------------------------------------------------
    def _then_refresh(self, done_text):
        def then(ok, text, _rows):
            if ok:
                self.say(done_text(text))
            else:
                self._refused(text)
            self.refresh()

        return then

    def _confirm(self, text):
        return qtshim.messagebox.askyesno("Caravan4URecomp", text)

    def on_backup(self):
        self.say("")
        self._call(("backup",), self._then_refresh(lambda name: self.tr(f"Backed up as {name}.", f"Copia hecha: {name}.")))

    def on_restore(self, name):
        if not self._confirm(self.tr(
                f"Restore \"{name}\"?\n\nIt happens the next time you start the game. The saves you have then are backed up first.",
                f"¿Restaurar «{name}»?\n\nSe hace la próxima vez que abras el juego. Antes se copian las partidas que tengas entonces.")):
            return
        self._call(("restore", name), self._then_refresh(lambda _t: self.tr("It will be restored when you start the game.",
                                                                           "Se restaurará al abrir el juego.")))

    def on_delete(self, name):
        if not self._confirm(self.tr(f"Delete the backup \"{name}\"?\n\nThis cannot be undone.",
                                     f"¿Borrar la copia «{name}»?\n\nNo se puede deshacer.")):
            return
        self._call(("delete", name), self._then_refresh(lambda _t: self.tr("The backup was deleted.", "Copia borrada.")))

    def on_cancel_restore(self):
        self._call(("unrestore",), self._then_refresh(lambda _t: self.tr("The restore was cancelled.", "Restauración cancelada.")))

    def on_cancel_import(self):
        self._call(("import-cancel",), self._then_refresh(lambda _t: self.tr("The import was cancelled.", "Importación cancelada.")))

    def on_import(self):
        folder = qtshim.filedialog.askdirectory(self.tr("Choose the folder with the saves", "Elige la carpeta con las partidas"), "")
        if not folder:
            return
        folder = os.path.normpath(folder)
        self.close_found()
        self.say(self.tr("Searching the folder...", "Buscando en la carpeta..."))

        def then(ok, text, rows):
            if not ok:
                self._refused(text)
                return
            self.say("")
            self.show_found(folder, *c4u_saves.sets_from(rows))

        self._call(("import-scan", folder), then)

    def on_import_quests(self):
        folder = qtshim.filedialog.askdirectory(self.tr("Choose the folder with the quests (quest1 to quest5)",
                                                        "Elige la carpeta con las misiones (quest1 a quest5)"), "")
        if not folder:
            return
        folder = os.path.normpath(folder)
        self.close_found()
        self.say(self.tr("Searching the folder...", "Buscando en la carpeta..."))

        def then(ok, text, rows):
            if not ok:
                self._refused(text)
                return
            odd, cut, sets = c4u_saves.sets_from(rows)
            quests = [found for found in sets if found["kind"] == "quests"]
            if not quests:
                self.say(self.tr("No quest files (quest1 to quest5) were found in that folder.",
                                 "En esa carpeta no hay archivos de misiones (quest1 a quest5)."), error=True)
                return
            self.say("")
            if len(quests) > 1 or cut:  # (several: the player picks which)
                self.show_found(folder, odd, cut, quests)
            elif quests[0]["why"]:
                self._refused(quests[0]["why"])
            else:
                self.on_import_set(folder, quests[0])

        self._call(("import-scan", folder), then)

    def close_found(self):
        _clear(self.found_lay)
        self.found.setVisible(False)

    def show_found(self, root, odd, cut, sets):
        _clear(self.found_lay)
        if cut:
            self.found_lay.addWidget(_wrapped(self.tr("The folder is too big and was not searched whole: choose a smaller one.",
                                                      "La carpeta es muy grande y no se revisó entera: elige una más pequeña."), WARNING, 10))
        if not sets:
            note = self.tr("No saves of this game were found in that folder.", "No se encontraron partidas de este juego en esa carpeta.")
            if odd:
                note += " " + self.tr(f"({odd} files have a save's name but another size.)",
                                      f"({odd} archivos tienen nombre de partida pero otro tamaño.)")
            self.found_lay.addWidget(_wrapped(note, MUTED, 10))
        for found in sets:
            row, h = new_row(10)
            if found["kind"] == "hunter":
                what = self.tr(f"Hunter ({found['files']})", f"Cazador ({found['files']})")
            elif found["kind"] == "quests":
                what = self.tr("Event and DLC quests only", "Solo misiones de evento y DLC")
            else:
                what = self.tr(f"Guild cards and quests ({found['files']} files)", f"Tarjetas y misiones ({found['files']} archivos)")
            label = Label(f"{what}  ·  {found['day']}", "#fff6e0", 10.5)
            set_tip(found["folder"], label)
            h.addWidget(label)
            inside = os.path.relpath(found["folder"], root) if found["folder"].lower().startswith(root.lower()) else found["folder"]
            if len(inside) > 34:  # the end of a long path says the most; the whole of it is in the tooltip
                inside = "…" + inside[-33:]
            where = Label("" if inside == "." else inside, MUTED, 9.5)
            where.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
            set_tip(found["folder"], where)
            h.addWidget(where, 1)
            if found["why"]:
                reason = Label(c4u_saves.why(found["why"], self.app.language() == "es"), ERROR, 9.5)
                reason.setWordWrap(True)
                reason.setFixedWidth(280)
                h.addWidget(reason)
            else:
                h.addWidget(Button(self.tr("Import", "Importar"), "default", lambda f=found, r=root: self.on_import_set(r, f), height=26, size=9.5))
            self.found_lay.addWidget(row)
        self.found.setVisible(True)

    def on_import_set(self, root, found):
        if found["kind"] == "quests":
            question = self.tr(
                f"Import the event and DLC quests of this folder?\n\n{found['folder']}\n\nThey go in the next time you start the game, "
                "in place of your downloaded quests. Your hunter, guild cards and Palicoes stay. Your saves are backed up first.",
                f"¿Importar las misiones de evento y DLC de esta carpeta?\n\n{found['folder']}\n\nEntran la próxima vez que abras el "
                "juego, en lugar de tus misiones descargadas. Tu cazador, tarjetas y camaradas no cambian. Antes se copian tus partidas.")
        else:
            question = None
        if not self._confirm(question or self.tr(
                f"Import the saves of this folder?\n\n{found['folder']}\n\nThey go in the next time you start the game, in place of the "
                "ones of the same kind. Your saves are backed up first.",
                f"¿Importar las partidas de esta carpeta?\n\n{found['folder']}\n\nEntran la próxima vez que abras el juego, en lugar de "
                "las del mismo tipo. Antes se copian tus partidas.")):
            return
        self._call(("import", root, found["kind"], found["folder"]), self._then_refresh(
            lambda _t: self.tr("Your current saves will be backed up first.", "Antes de aplicarla se copian tus partidas actuales.")))
