# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""The widgets of the options, made from the schema in c4u_options.py: one card per section, in two columns, with the explanation of each
option in a tooltip (the ⓘ next to its name). Which section goes where on a page is decided by the window (c4u_launcher_qt.py).

Every change is written to Caravan4URecomp.ini at once (the game is closed while the launcher is open, so everything can be changed here,
also what the in-game menu can only apply after a restart).
"""

from PySide6.QtCore import QEvent, QRectF, QSize, Qt
from PySide6.QtGui import QColor, QGuiApplication, QKeySequence, QPainter, QPen
from PySide6.QtWidgets import QBoxLayout, QComboBox, QGridLayout, QHBoxLayout, QPushButton, QScrollArea, QVBoxLayout, QWidget

import qtanim
import qtshim
from qtglass import GlassPanel
from qtshim import Button, Entry, Label, OptionMenu, Slider, Switch

MUTED = "#c7b48f"
ERROR = "#ff9a86"
WARNING = "#ffcf6e"

# the section titles of c4u_options.py in Spanish
SECTIONS_ES = {
    "Window": "Ventana", "3DS screens": "Pantallas de la 3DS", "Quality": "Calidad", "Performance": "Rendimiento", "Effects": "Efectos",
    "HUD": "HUD de caza", "Hunt information": "Información de caza", "Comforts": "Comodidades", "Input devices": "Dispositivos",
    "Shortcuts": "Atajos", "Extra buttons": "Botones extra", "End of quest": "Fin de misión", "Profile and hosting": "Perfil y anfitrión",
    "Connection": "Conexión", "Advanced": "Avanzado", "Backups": "Copias automáticas", "Cheats": "Trucos", "Game audio": "Audio del juego",
    "Language": "Idioma", "Integration": "Integración", "Diagnostics": "Diagnóstico", "Game files": "Archivos del juego",
}
CREAM = "#e3d8bd"
GOLD_TEXT = "#eab84c"

# the shortcuts shown as a table: (name in English and Spanish, the keyboard's option, the controller's option)
SHORTCUTS = (
    ("Skip a cutscene", "Saltar cinemática", "skip_key", "skip_pad"),
    ("Open the map", "Abrir el mapa", "map_key", "map_pad"),
)

# the buttons a controller can give (SDL's names), as the value the game's ini keeps: b<N> a button, a<N>+ an axis pulled
PAD_CHOICES = [
    ("", "None", "Ninguno"),
    ("b0", "A / Cross", "A / Cruz"),
    ("b1", "B / Circle", "B / Círculo"),
    ("b2", "X / Square", "X / Cuadrado"),
    ("b3", "Y / Triangle", "Y / Triángulo"),
    ("b4", "View / Create", "View / Create"),
    ("b6", "Start / Options", "Start / Options"),
    ("b20", "PS touchpad", "Panel táctil PS"),
    ("b7", "L3 (left stick)", "L3 (stick izq.)"),
    ("b8", "R3 (right stick)", "R3 (stick der.)"),
    ("b9", "L1 / LB", "L1 / LB"),
    ("b10", "R1 / RB", "R1 / RB"),
    ("a4+", "L2 / LT", "L2 / LT"),
    ("a5+", "R2 / RT", "R2 / RT"),
    ("b11", "D-pad up", "Cruceta arriba"),
    ("b12", "D-pad down", "Cruceta abajo"),
    ("b13", "D-pad left", "Cruceta izquierda"),
    ("b14", "D-pad right", "Cruceta derecha"),
]

# Qt's name of a key -> SDL's (the game finds the key with SDL_GetKeyFromName, which ignores case)
_QT_TO_SDL = {"Esc": "Escape", "Return": "Return", "Enter": "Return", "Backspace": "Backspace", "Del": "Delete", "Ins": "Insert",
              "PgUp": "PageUp", "PgDown": "PageDown", "Caps Lock": "CapsLock", "Space": "Space", "Tab": "Tab", "Backtab": "Tab"}
# the keys the program uses itself while the game runs (F1 the in-game menu, F2 the touch popup, F8 the log mark, F11 full screen): they
# cannot be given to the skip, or one press would do two things
RESERVED_KEYS = {"F1", "F2", "F3", "F8", "F11", "Escape"}


def display_choices(screens, current):
    """The monitors by what they are, not by number: [(value of the ini, English, Spanish)] and the value to show as chosen.
    The game takes `display` as a place in SDL's list, where the main display is the first one (0) and -1 also means the main one."""
    choices = [("-1", "Main", "Principal")]
    for index in range(1, screens):
        number = "" if screens == 2 else f" {index}"
        choices.append((str(index), f"Secondary{number}", f"Secundaria{number}"))
    shown = "-1" if current in ("0", "") else current
    if all(value != shown for value, _, _ in choices):  # asks for a display that is not there now: the game opens on the main one
        choices.append((shown, "Secondary (not connected)", "Secundaria (no conectada)"))
    return choices, shown


class InfoDot(QWidget):
    """The small "i" next to an option's name: resting the mouse on it (or on the name) shows the explanation."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedSize(18, 18)
        self.setCursor(Qt.CursorShape.WhatsThisCursor)

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        hover = self.underMouse()
        color = QColor("#f2c968" if hover else MUTED)
        p.setPen(QPen(color, 1.3))
        p.drawEllipse(QRectF(2.5, 2.5, 13, 13))
        p.setFont(qtshim.font(8.5, True))
        p.drawText(QRectF(2.5, 2, 13, 13), Qt.AlignmentFlag.AlignCenter, "i")

    def enterEvent(self, event):
        self.update()
        super().enterEvent(event)

    def leaveEvent(self, event):
        self.update()
        super().leaveEvent(event)


def set_tip(text, *widgets):
    for w in widgets:
        w.setToolTip(qtanim.tip_html(text) if text else "")


def with_tip(widget, text):
    """`widget` followed by its ⓘ, packed to the left."""
    holder = QWidget()
    h = QHBoxLayout(holder)
    h.setContentsMargins(0, 0, 0, 0)
    h.setSpacing(6)
    h.addWidget(widget)
    dot = InfoDot()
    h.addWidget(dot)
    h.addStretch(1)
    set_tip(text, widget, dot)
    return holder


def make_card(title=None):
    card = GlassPanel("card", 16)
    lay = QVBoxLayout(card)
    lay.setContentsMargins(18, 14, 18, 14)
    lay.setSpacing(10)
    if title:
        lay.addWidget(Label(title.upper(), GOLD_TEXT, 10, bold=True))
    return card, lay


class Columns(QWidget):
    """Two columns of cards side by side; one under the other when the window is too narrow for two."""

    NARROWEST = 860  # px of page width: under this, always one column

    def __init__(self, left=(), right=(), parent=None):
        super().__init__(parent)
        self._box = QBoxLayout(QBoxLayout.Direction.LeftToRight, self)
        self._box.setContentsMargins(0, 0, 0, 0)
        self._box.setSpacing(12)
        self._sides = []
        for cards in (left, right):
            side = QWidget()
            column = QVBoxLayout(side)
            column.setContentsMargins(0, 0, 0, 0)
            column.setSpacing(12)
            for card in cards:
                column.addWidget(card)
            column.addStretch(1)
            self._box.addWidget(side, 1)
            self._sides.append(side)

    def side_by_side(self):
        return self._box.direction() == QBoxLayout.Direction.LeftToRight

    def minimumSizeHint(self):
        # the width of ONE column: otherwise the two together would keep the page from ever being narrow enough to stack them
        width = max(side.minimumSizeHint().width() for side in self._sides)
        return QSize(width, self._box.minimumSize().height())

    def resizeEvent(self, event):
        # side by side when both really fit: each side gets half, so the wider of the two counts twice
        needed = 2 * max(side.minimumSizeHint().width() for side in self._sides) + self._box.spacing()
        fits = self.width() >= max(self.NARROWEST, needed)
        wanted = QBoxLayout.Direction.LeftToRight if fits else QBoxLayout.Direction.TopToBottom
        if wanted != self._box.direction():
            self._box.setDirection(wanted)
            self.updateGeometry()
        super().resizeEvent(event)


def scroll_page(inner):
    area = QScrollArea()
    area.setWidgetResizable(True)
    area.setFrameShape(QScrollArea.Shape.NoFrame)
    area.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
    area.viewport().setAutoFillBackground(False)
    inner.setAutoFillBackground(False)
    area.setWidget(inner)
    return area


class KeyCapture(QPushButton):
    """A button that shows a key and, when pressed, takes the next key as the new one (Esc cancels)."""

    def __init__(self, value, on_change, tr, parent=None):
        super().__init__(parent)
        self._tr = tr
        self._value = value
        self._on_change = on_change
        self._waiting = False
        self.setMinimumHeight(34)
        self.setMinimumWidth(110)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFont(qtshim.font(10.5, True))
        self.setStyleSheet(
            "QPushButton { background: rgba(13,8,4,185); color: #fff6e0; border: 1px solid rgba(255,255,255,45); border-radius: 9px; padding: 4px 12px; }"
            "QPushButton:hover { border: 1px solid #d4922a; }"
        )
        self.clicked.connect(self._start)
        self._show()

    def _show(self):
        if self._waiting:
            self.setText(self._tr("Press a key...", "Pulsa una tecla..."))
        else:
            self.setText(self._value or self._tr("None", "Ninguna"))

    def _start(self):
        self._waiting = True
        self._show()
        self.setFocus()
        self.grabKeyboard()

    def set(self, value):
        self._value = value
        self._waiting = False
        self._show()

    def get(self):
        return self._value

    def event(self, event):
        # Tab and Shift+Tab move the focus in Qt before keyPressEvent sees them: while a key is awaited they are the key (Tab is the skip's default)
        if self._waiting and event.type() == QEvent.Type.KeyPress and event.key() in (Qt.Key.Key_Tab, Qt.Key.Key_Backtab):
            self.keyPressEvent(event)
            return True
        return super().event(event)

    def keyPressEvent(self, event):
        if not self._waiting:
            return super().keyPressEvent(event)
        if event.key() in (Qt.Key.Key_Shift, Qt.Key.Key_Control, Qt.Key.Key_Alt, Qt.Key.Key_Meta):
            return  # a modifier alone: wait for the key it goes with
        name = ""
        if event.key() != Qt.Key.Key_Escape:
            name = QKeySequence(event.key()).toString()
            name = _QT_TO_SDL.get(name, name)
        if name in RESERVED_KEYS:  # keep waiting: say why in the button itself
            self.setText(self._tr(f"{name} is taken. Another...", f"{name} está ocupada. Otra..."))
            event.accept()
            return
        self.releaseKeyboard()
        self._waiting = False
        if name:
            self._value = name
            self._on_change(name)
        self._show()
        event.accept()

    def focusOutEvent(self, event):
        if self._waiting:
            self.releaseKeyboard()
            self._waiting = False
            self._show()
        super().focusOutEvent(event)


class OptionsForm:
    """Builds the cards of options and keeps their widgets in step with the ini."""

    def __init__(self, schema, store, lang_fn, on_changed=None):
        self.schema = schema  # the module c4u_options
        self.store = store    # .get(key) -> str (effective), .set(key, value)
        self.lang = lang_fn
        self.on_changed = on_changed or (lambda key: None)
        self.widgets = {}     # key -> (kind, widget)
        self.rows = {}        # key -> row widget (hidden / disabled by depends_on)
        self._tips = {}       # key -> (its explanation, the widgets that show it)
        self._errors = {}     # key -> the line under a text box that says why what was typed was not saved
        self._quiet = False

    def tr(self, en, es):
        return es if self.lang() == "es" else en

    def label_of(self, opt):
        return (opt.label_es or opt.label_en or opt.key) if self.lang() == "es" else (opt.label_en or opt.key)

    def help_of(self, opt):
        return (opt.help_es or opt.help_en) if self.lang() == "es" else opt.help_en

    def section_title(self, section):
        return SECTIONS_ES.get(section, section) if self.lang() == "es" else section

    def value_text(self, key, value=None):
        """A value of `key` as the player reads it (the ini's "default", "on", "popup"... are not for showing)."""
        value = self.store.get(key) if value is None else value
        opt = self.schema.by_key(key)
        if opt.kind == "bool":
            return self.tr("on", "sí") if value == "on" else self.tr("off", "no")
        for choice, en, es in opt.choices:
            if choice.lower() == value.lower():
                return self.tr(en, es)
        return value

    # ---- cards -----------------------------------------------------------------------------------------------------------
    def options_of(self, tab, section=None):
        return [o for o in self.schema.by_tab(tab) if o.visible and (section is None or o.section == section)]

    def section_card(self, tab, section):
        """(card, its layout) with every option of that section, in the schema's order."""
        card, lay = make_card(self.section_title(section))
        options = self.options_of(tab, section)
        if section == "Shortcuts":
            self._shortcuts(lay)
            return card, lay
        for opt in options:
            if opt.key == "height":
                continue  # (drawn in the width's row)
            lay.addWidget(self._size_row() if opt.key == "width" else self._row(opt))
        return card, lay

    def grid_card(self, tab, section, columns=3):
        """A wide card for many small options: a grid instead of one long list."""
        card, lay = make_card(self.section_title(section))
        grid = QGridLayout()
        grid.setHorizontalSpacing(28)
        grid.setVerticalSpacing(10)
        for i, opt in enumerate(self.options_of(tab, section)):
            grid.addWidget(self._row(opt, compact=True), i // columns, i % columns)
        for column in range(columns):
            grid.setColumnStretch(column, 1)
        lay.addLayout(grid)
        return card, lay

    def _tip_text(self, key):
        """The option's explanation and, while it is greyed out, what has to be set to use it."""
        opt = self.schema.by_key(key)
        text = self._tips[key][0]
        needs = []
        for other, negated, wanted in self._conditions(opt):
            if (self.store.get(other) == wanted) != negated:
                continue
            name = self.label_of(self.schema.by_key(other))
            value = self.value_text(other, wanted)
            if self.schema.by_key(other).kind == "bool":
                needs.append(self.tr(f"turn {value} \"{name}\"", f"{'activa' if wanted == 'on' else 'apaga'} «{name}»"))
            elif negated:
                needs.append(self.tr(f"\"{name}\" other than {value}", f"«{name}» distinto de {value}"))
            else:
                needs.append(self.tr(f"\"{name}\" set to {value}", f"«{name}» en {value}"))
        if needs:
            text += "\n\n" + self.tr("To use it: ", "Para usarla: ") + ", ".join(needs) + "."
        return text

    def _explain(self, key, text, *widgets):
        self._tips[key] = (text, widgets)
        set_tip(text, *widgets)

    def _name(self, opt):
        """The option's name with its ⓘ: (holder, the widgets that carry the tooltip)."""
        label = Label(self.label_of(opt), CREAM, 10.5)
        holder = with_tip(label, "")
        return holder, [label, holder.findChild(InfoDot)]

    def _with_error(self, row, *keys):
        """A row with a line under it for the reason a typed value was refused."""
        holder = QWidget()
        column = QVBoxLayout(holder)
        column.setContentsMargins(0, 0, 0, 0)
        column.setSpacing(3)
        column.addWidget(row)
        error = Label("", ERROR, 9.5)
        error.setWordWrap(True)
        error.setAlignment(Qt.AlignmentFlag.AlignRight)
        error.setVisible(False)
        column.addWidget(error)
        for key in keys:
            self._errors[key] = error
            self.rows[key] = holder
        return holder

    def _combo(self, key, choices, current, width):
        w = OptionMenu([])
        w.clear()
        for value, en, es in choices:
            w.addItem(es if self.lang() == "es" else en, value)
        if current and w.findData(current) < 0:
            w.addItem(current, current)
        w.set(current)
        w.setSizeAdjustPolicy(QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        w.setFixedWidth(width)
        w.currentIndexChanged.connect(lambda _i, k=key: self._changed(k))
        return w

    def _text_box(self, key, width):
        w = Entry("", width)
        w.setText(self.store.get(key))
        w.editingFinished.connect(lambda k=key: self._changed(k))
        return w

    def _row(self, opt, compact=False):
        key = opt.key
        row = QWidget()
        h = QHBoxLayout(row)
        h.setContentsMargins(0, 0, 0, 0)
        h.setSpacing(10)
        current = self.store.get(key)
        text = self.help_of(opt)
        self.rows[key] = row

        if opt.kind == "bool":
            w = Switch(self.label_of(opt), lambda k=key: self._changed(k))
            self._set_toggle(w, current == "on")
            holder = with_tip(w, "")
            h.addWidget(holder, 1)
            self.widgets[key] = ("bool", w)
            self._explain(key, text, w, holder.findChild(InfoDot))
            return row

        name, tipped = self._name(opt)
        h.addWidget(name, 1)
        if key == "display":
            choices, shown = display_choices(len(QGuiApplication.screens()), current)
            w = self._combo(key, choices, shown, 220)
            h.addWidget(w)
            self.widgets[key] = ("display", w)
        elif opt.kind == "choice":
            narrow = key in ("kick", "target", "skip_end", "skip_end_hold")  # (short choices under long names)
            w = self._combo(key, opt.choices, current, 140 if compact else 130 if narrow else 210)
            h.addWidget(w)
            self.widgets[key] = ("choice", w)
        elif opt.kind == "int" and (opt.max - opt.min) // (opt.step or 1) <= 400:
            step, lo, hi = opt.step or 1, opt.min, opt.max
            w = Slider(0, max(1, (hi - lo) // step))
            w.setMinimumWidth(110)
            w.setMaximumWidth(210)
            value_label = Label("", GOLD_TEXT, 10.5, bold=True)
            value_label.setMinimumWidth(48)

            def moved(index, k=key, lo=lo, step=step, unit=opt.unit, vl=value_label):
                vl.setText(f"{lo + index * step}{unit}")
                if not self._quiet:
                    self._changed(k)

            w._command = moved
            try:
                v = int(float(current))
            except ValueError:
                v = lo
            w.set(round((min(max(v, lo), hi) - lo) / step))
            value_label.setText(f"{min(max(v, lo), hi)}{opt.unit}")
            h.addWidget(w, 1)
            h.addWidget(value_label)
            self.widgets[key] = ("int", (w, lo, step))
        elif opt.kind == "int":  # a wide range (a port): a number box, not a slider
            w = self._text_box(key, 110)
            h.addWidget(w)
            self.widgets[key] = ("number", w)
        elif opt.kind == "padbutton":
            w = self._combo(key, PAD_CHOICES, current, 180)
            h.addWidget(w)
            self.widgets[key] = ("padbutton", w)
        elif opt.kind == "key":
            w = KeyCapture(current, lambda v, k=key: self._changed(k), self.tr)
            h.addWidget(w)
            self.widgets[key] = ("key", w)
        else:  # text
            w = self._text_box(key, 230)
            h.addWidget(w)
            self.widgets[key] = ("text", w)
        self._explain(key, text, w, *tipped)
        if self.widgets[key][0] in ("text", "number"):
            return self._with_error(row, key)
        return row

    def _size_row(self):
        """The window's width and height in one row."""
        row = QWidget()
        h = QHBoxLayout(row)
        h.setContentsMargins(0, 0, 0, 0)
        h.setSpacing(8)
        label = Label(self.tr("Window size", "Tamaño de la ventana"), CREAM, 10.5)
        name = with_tip(label, "")
        h.addWidget(name, 1)
        boxes = {}
        for key in ("width", "height"):
            boxes[key] = self._text_box(key, 74)
            self.widgets[key] = ("number", boxes[key])
        h.addWidget(boxes["width"])
        h.addWidget(Label("×", MUTED, 11))
        h.addWidget(boxes["height"])
        for key, box in boxes.items():
            extra = [label, name.findChild(InfoDot)] if key == "width" else []
            self._explain(key, self.help_of(self.schema.by_key(key)) if not extra else
                          self.tr("Initial width and height of the window when not in fullscreen.",
                                  "Ancho y alto iniciales de la ventana cuando no está en pantalla completa."), box, *extra)
        return self._with_error(row, "width", "height")

    def _shortcuts(self, lay):
        """A table: the action, its keyboard key and its controller button."""
        grid = QGridLayout()
        grid.setHorizontalSpacing(10)
        grid.setVerticalSpacing(8)
        grid.addWidget(Label(self.tr("Action", "Acción"), MUTED, 9.5), 0, 0)
        grid.addWidget(Label(self.tr("Keyboard", "Teclado"), MUTED, 9.5), 0, 1)
        grid.addWidget(Label(self.tr("Controller", "Mando"), MUTED, 9.5), 0, 2)
        for line, (en, es, key_option, pad_option) in enumerate(SHORTCUTS, 1):
            label = Label(self.tr(en, es), CREAM, 10.5)
            key_help = self.help_of(self.schema.by_key(key_option))
            pad_help = self.help_of(self.schema.by_key(pad_option))
            name = with_tip(label, self.tr("Keyboard: ", "Teclado: ") + key_help + "\n\n" + self.tr("Controller: ", "Mando: ") + pad_help)
            grid.addWidget(name, line, 0)
            key = KeyCapture(self.store.get(key_option), lambda v, k=key_option: self._changed(k), self.tr)
            key.setMinimumWidth(88)
            grid.addWidget(key, line, 1)
            self.widgets[key_option] = ("key", key)
            self.rows[key_option] = key
            self._explain(key_option, key_help, key)
            pad = self._combo(pad_option, PAD_CHOICES, self.store.get(pad_option), 146)
            grid.addWidget(pad, line, 2)
            self.widgets[pad_option] = ("padbutton", pad)
            self.rows[pad_option] = pad
            self._explain(pad_option, pad_help, pad)
        grid.setColumnStretch(0, 1)
        lay.addLayout(grid)

    @staticmethod
    def _set_toggle(w, on):
        if hasattr(w, "select"):
            w.select() if on else w.deselect()
        else:
            w.setChecked(bool(on))

    # ---- values -------------------------------------------------------------------------------------------------------------
    def read(self, key):
        kind, w = self.widgets[key]
        if kind == "bool":
            return "on" if w.isChecked() else "off"
        if kind in ("choice", "padbutton", "display"):
            return str(w.get())
        if kind == "int":
            slider, lo, step = w
            return str(lo + slider.value() * step)
        if kind == "key":
            return w.get()
        return w.text().strip()

    def write(self, key, value):
        """Shows `value` in the widget of `key` (without writing it again)."""
        kind, w = self.widgets[key]
        self._quiet = True
        try:
            if kind == "bool":
                self._set_toggle(w, value == "on")
            elif kind == "display":
                choices, shown = display_choices(len(QGuiApplication.screens()), value)
                w.blockSignals(True)
                w.clear()
                for item, en, es in choices:
                    w.addItem(es if self.lang() == "es" else en, item)
                w.set(shown)
                w.blockSignals(False)
            elif kind in ("choice", "padbutton"):
                w.set(value)
            elif kind == "int":
                slider, lo, step = w
                try:
                    slider.set(round((int(float(value)) - lo) / step))
                    slider._command(slider.value())  # (set() is silent: the number next to the slider has to follow)
                except ValueError:
                    pass
            elif kind == "key":
                w.set(value)
            else:  # text and number
                w.setText(value)
                self._show_error(key, "")
        finally:
            self._quiet = False

    # ---- changes ------------------------------------------------------------------------------------------------------------
    def _show_error(self, key, text):
        line = self._errors.get(key)
        if line is not None:
            line.setText(text)
            line.setVisible(bool(text))

    def error_text(self, key, message):
        """Why a typed value was not saved, in the launcher's language (`message` is the schema's, in English)."""
        opt = self.schema.by_key(key)
        if opt.kind == "int":
            if opt.max >= 2_147_483_647:
                why = self.tr(f"Write a whole number, {opt.min} or more.", f"Escribe un número entero de {opt.min} o más.")
            else:
                why = self.tr(f"Write a whole number from {opt.min} to {opt.max}.", f"Escribe un número entero de {opt.min} a {opt.max}.")
        elif key == "nick":
            why = self.tr(message, "Usa de 4 a 20 letras, números, espacios, puntos, guiones o guiones bajos.")
        elif key == "join_address":
            why = self.tr(message, "Escribe un nombre o una IPv4, con :PUERTO si hace falta (de 1 a 65535).")
        else:
            why = self.tr(message, "Ese valor no vale.")
        return self.tr("Not saved. ", "No se guardó. ") + why

    def _changed(self, key):
        if self._quiet or key not in self.widgets:
            return
        opt = self.schema.by_key(key)
        value = self.read(key)
        ok, normal = self.schema.validate(key, value)
        if not ok:
            self._show_error(key, self.error_text(key, normal))
            return
        self._show_error(key, "")
        self.store.set(key, normal)
        self.refresh_dependencies()
        self.on_changed(key)

    @staticmethod
    def _conditions(opt):
        """[(other key, negated, value)] from "a=1,b!=off": all of them must hold for the option to be of use."""
        out = []
        for part in filter(None, opt.depends_on.split(",")):
            negated = "!=" in part
            other, wanted = part.split("!=" if negated else "=", 1)
            out.append((other, negated, wanted))
        return out

    def refresh_dependencies(self):
        for key, row in self.rows.items():
            opt = self.schema.by_key(key)
            conditions = self._conditions(opt)
            if not conditions:
                continue
            on = all((self.store.get(other) == wanted) != negated for other, negated, wanted in conditions)
            if conditions[0][0] == "hud_parts":  # (the per-part HUD sizes are hidden, not just greyed, while the switch is off)
                row.setVisible(on)
                continue
            row.setEnabled(on)
            if key in self._tips:
                set_tip(self._tip_text(key), *self._tips[key][1])

    def reset(self, keys):
        for key in keys:
            if key in self.widgets:
                default = self.schema.by_key(key).default
                self.store.set(key, default)
                self.write(key, default)
        self.refresh_dependencies()
        self.on_changed("")

    def reset_tab(self, tab):
        self.reset([opt.key for opt in self.schema.by_tab(tab)])

    def reset_button(self, tab, confirm):
        """The page's "restore" button; `confirm(text) -> bool` is asked first."""
        def ask():
            count = len(self.options_of(tab))
            if confirm(self.tr(f"Put the {count} options of this page back to their default values?",
                               f"¿Volver a los valores por defecto las {count} opciones de esta página?")):
                self.reset_tab(tab)

        return Button(self.tr("Restore defaults of this page", "Restaurar los valores de esta página"), "default", ask, height=32, size=10)

    def reload_all(self):
        # only the controls that show something else than the file: rewriting every one made the whole page flicker each time the
        # launcher refreshed (when the game closes, for one)
        for key in self.widgets:
            wanted = self.store.get(key)
            try:
                if self.read(key) == wanted or (self.widgets[key][0] == "display" and self.read(key) == "-1" and wanted == "0"):
                    continue
            except Exception:
                pass
            self.write(key, wanted)
        self.refresh_dependencies()
