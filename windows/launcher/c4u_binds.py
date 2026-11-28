# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""Which key and which controller button is each 3DS button: the ini's key_<button> and pad_<button>, the ones the in-game menu
(F1 > Controls) writes. Empty means the program's own binding; pad_<button> = none leaves the controller without it."""

from PySide6.QtCore import QEvent, Qt
from PySide6.QtGui import QKeySequence
from PySide6.QtWidgets import QComboBox, QGridLayout, QHBoxLayout, QPushButton, QVBoxLayout, QWidget

import qtshim
from qtshim import Label, OptionMenu

MUTED = "#c7b48f"
CREAM = "#e3d8bd"
WARNING = "#ffcf6e"

# (the ini's name, shown in English, shown in Spanish, the program's own keys as windows/win_main.cpp takes them from
# mh4n/port/app/config.cpp: " | " between two of them)
BUTTONS = (
    ("a", "A", "A", "F | Mouse Right"),
    ("b", "B", "B", "Space"),
    ("x", "X", "X", "Mouse Left | V"),
    ("y", "Y", "Y", "E"),
    ("l", "L", "L", "Left Ctrl | Mouse Middle"),
    ("r", "R", "R", "Left Shift | Mouse 4"),
    ("zl", "ZL", "ZL", "Q"),
    ("zr", "ZR", "ZR", "C"),
    ("start", "Start", "Start", "Return"),
    ("select", "Select", "Select", "Backspace"),
    ("up", "D-pad up", "Cruceta ↑", "Up"),
    ("down", "D-pad down", "Cruceta ↓", "Down"),
    ("left", "D-pad left", "Cruceta ←", "Left"),
    ("right", "D-pad right", "Cruceta →", "Right"),
)
# the keys the two sticks have (they cannot be changed here)
STICK_KEYS = ("W", "A", "S", "D", "O", "L", "K", ";")
BIND_KEYS = tuple(f"{device}_{name}" for name, *_ in BUTTONS for device in ("key", "pad"))


def duplicates(get, pad_names=None):
    """[(what, [the uses])] of every keyboard key, and every controller button chosen here, that does two jobs.
    `get(key)` gives the ini's value ('' = the program's own binding)."""
    uses = {}
    for name, en, es, default in BUTTONS:
        value = get(f"key_{name}")
        for key in (value or default).split("|"):
            if key.strip():
                uses.setdefault(("key", key.strip().lower()), []).append((key.strip(), en, es))
        pad = get(f"pad_{name}")
        if pad and pad != "none":
            uses.setdefault(("pad", pad.lower()), []).append((pad, en, es))
    for option, en, es, default in (("skip_key", "Skip a cutscene", "Saltar cinemática", "Tab"), ("map_key", "Open the map", "Abrir el mapa", "M")):
        value = get(option) or default
        if value.lower() != "none":
            uses.setdefault(("key", value.lower()), []).append((value, en, es))
    for key in STICK_KEYS:
        if ("key", key.lower()) in uses:
            uses[("key", key.lower())].append((key, "a stick", "un stick"))
    out = []
    for (device, value), found in uses.items():
        if len(found) > 1:
            shown = found[0][0]
            if device == "pad" and pad_names:
                shown = pad_names.get(value, shown)
            out.append((shown, [(en, es) for _s, en, es in found]))
    return out


def sdl_name(event):
    """SDL's name of the key of a Qt key event; '' when it cannot be bound."""
    key = event.key()
    if key == Qt.Key.Key_Shift:
        return "Right Shift" if event.nativeScanCode() == 54 else "Left Shift"
    if key == Qt.Key.Key_Control:
        return "Right Ctrl" if event.nativeScanCode() & 0x100 else "Left Ctrl"
    if key in (Qt.Key.Key_Alt, Qt.Key.Key_AltGr, Qt.Key.Key_Meta):
        return ""  # (Alt is the stylus with the mouse camera; the Windows key belongs to Windows)
    name = QKeySequence(key).toString()
    names = {"Esc": "Escape", "Enter": "Return", "Del": "Delete", "Ins": "Insert", "PgUp": "PageUp", "PgDown": "PageDown",
             "Caps Lock": "CapsLock", "Backtab": "Tab"}
    name = names.get(name, name)
    if event.modifiers() & Qt.KeyboardModifier.KeypadModifier and len(name) == 1 and (name.isdigit() or name in "+-*/."):
        return f"Keypad {name}"
    if key == Qt.Key.Key_Enter:
        return "Keypad Enter"
    return name


class BindCapture(QPushButton):
    """The keyboard key of one 3DS button: a click takes the next key (Esc cancels); a right click goes back to the program's own."""

    def __init__(self, default, on_change, tr, reserved, parent=None):
        super().__init__(parent)
        self._default = default
        self._on_change = on_change
        self._tr = tr
        self._reserved = reserved
        self._value = ""
        self._waiting = False
        self.setFixedSize(104, 30)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setContextMenuPolicy(Qt.ContextMenuPolicy.PreventContextMenu)
        self.clicked.connect(self._start)
        self._show()

    def _show(self):
        own = not self._value
        if self._waiting:
            text, color = self._tr("Press...", "Pulsa..."), WARNING
        else:
            text = self._value or self._default.split("|")[0].strip()
            color = MUTED if own else "#fff6e0"
        self.setText(self.fontMetrics().elidedText(text, Qt.TextElideMode.ElideRight, 92))
        self.setFont(qtshim.font(10, not own))
        self.setStyleSheet(
            f"QPushButton {{ background: rgba(13,8,4,185); color: {color}; border: 1px solid rgba(255,255,255,{40 if own else 90});"
            " border-radius: 8px; padding: 2px 6px; } QPushButton:hover { border: 1px solid #d4922a; }")
        keys = (self._value or self._default).replace("|", self._tr("or", "o"))
        state = self._tr("The program's own", "La del programa") if own else self._tr("Yours", "La tuya")
        self.setToolTip(f"{state}: {keys}\n" + self._tr("Click to change it. Right click: the program's own.",
                                                         "Clic para cambiarla. Clic derecho: la del programa."))

    def set(self, value):
        self._value = value
        self._waiting = False
        self._show()

    def get(self):
        return self._value

    def _start(self):
        self._waiting = True
        self._show()
        self.setFocus()
        self.grabKeyboard()

    def _stop(self):
        if self._waiting:
            self.releaseKeyboard()
            self._waiting = False
            self._show()

    def _choose(self, value):
        self._value = value
        self._stop()
        self._show()
        self._on_change(value)

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.RightButton:
            self._choose("")
            return
        super().mousePressEvent(event)

    def event(self, event):
        # Tab moves the focus in Qt before keyPressEvent sees it
        if self._waiting and event.type() == QEvent.Type.KeyPress and event.key() in (Qt.Key.Key_Tab, Qt.Key.Key_Backtab):
            self.keyPressEvent(event)
            return True
        return super().event(event)

    def keyPressEvent(self, event):
        if not self._waiting:
            return super().keyPressEvent(event)
        event.accept()
        if event.key() == Qt.Key.Key_Escape:
            self._stop()
            return
        name = sdl_name(event)
        if not name:
            return
        if name in self._reserved:  # keep waiting: say why in the button itself
            self.setText(self._tr(f"{name}: taken", f"{name}: ocupada"))
            return
        self._choose(name)

    def focusOutEvent(self, event):
        self._stop()
        super().focusOutEvent(event)


class BindingTable(QWidget):
    """The 14 buttons of the 3DS in two halves, and the line that says when something does two jobs (always visible then)."""

    def __init__(self, store, pad_choices, tr, reserved, on_changed, parent=None):
        super().__init__(parent)
        self.store = store
        self.tr_ = tr
        self.on_changed = on_changed
        self.keys = {}
        self.pads = {}
        choices = [("", "Default", "Por defecto"), ("none", "None", "Ninguno")] + [c for c in pad_choices if c[0]]
        spanish = tr("x", "y") == "y"
        self.pad_names = {value: (es if spanish else en) for value, en, es in choices}

        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(6)
        halves = QHBoxLayout()
        halves.setSpacing(28)
        outer.addLayout(halves)
        for part in (BUTTONS[:7], BUTTONS[7:]):
            grid = QGridLayout()
            grid.setHorizontalSpacing(8)
            grid.setVerticalSpacing(5)
            for column, (en, es) in enumerate((("Button", "Botón"), ("Keyboard", "Teclado"), ("Controller", "Mando"))):
                grid.addWidget(Label(tr(en, es), MUTED, 9.5), 0, column)
            for line, (name, en, es, default) in enumerate(part, 1):
                grid.addWidget(Label(tr(en, es), CREAM, 10.5), line, 0)
                key = BindCapture(default, lambda value, k=f"key_{name}": self._set(k, value), tr, reserved)
                grid.addWidget(key, line, 1)
                self.keys[f"key_{name}"] = key
                pad = OptionMenu([])
                pad.clear()
                for value, text_en, text_es in choices:
                    pad.addItem(text_es if spanish else text_en, value)
                pad.setSizeAdjustPolicy(QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
                pad.setFixedWidth(138)
                pad.setMinimumHeight(30)
                pad.currentIndexChanged.connect(lambda _i, k=f"pad_{name}", w=pad: self._set(k, str(w.get())))
                grid.addWidget(pad, line, 2)
                self.pads[f"pad_{name}"] = pad
            grid.setColumnStretch(0, 1)
            halves.addLayout(grid, 1)
        self.warning = Label("", WARNING, 10)
        self.warning.setWordWrap(True)
        self.warning.setVisible(False)
        outer.addWidget(self.warning)
        self._quiet = False
        self.reload()

    def _set(self, key, value):
        if self._quiet:
            return
        self.store.set(key, value)
        self.refresh_warning()
        self.on_changed(key)

    def reload(self):
        """Shows what the ini says."""
        self._quiet = True
        try:
            for key, widget in self.keys.items():
                value = self.store.get(key)
                if widget.get() != value:
                    widget.set(value)
            for key, widget in self.pads.items():
                value = self.store.get(key).lower()
                if value and widget.findData(value) < 0:
                    widget.addItem(value, value)
                if str(widget.get()) != value:
                    widget.setCurrentIndex(max(0, widget.findData(value)))
        finally:
            self._quiet = False
        self.refresh_warning()

    def reset(self):
        """Every button back to the program's own bindings (only the lines that say something else are written)."""
        for key in BIND_KEYS:
            if self.store.get(key):
                self.store.set(key, "")
        self.reload()
        self.on_changed("")

    def refresh_warning(self):
        lines = []
        for shown, uses in duplicates(self.store.get, self.pad_names):
            where = self.tr_(" and ", " y ").join(self.tr_(en, es) for en, es in uses)
            lines.append(self.tr_(f"⚠ \"{shown}\" is on {where}.", f"⚠ «{shown}» está en {where}."))
        self.warning.setText("\n".join(lines[:4]))
        self.warning.setVisible(bool(lines))
