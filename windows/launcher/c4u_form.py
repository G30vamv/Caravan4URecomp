# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""The widgets of the options, made from the schema in c4u_options.py, and the pieces the pages are built with.

A page is one pane of glass (Sheet). Inside it there are no boxes: groups are a title with a thin line after it, in two columns. Every
row has the option's name on the left (its explanation in a tooltip, on the ⓘ) and its control against the right edge. Which group
goes where is decided by the window (c4u_launcher_qt.py).

Every change is written to Caravan4URecomp.ini at once (the game is closed while the launcher is open, so everything can be changed here,
also what the in-game menu can only apply after a restart).
"""

from PySide6.QtCore import QEvent, QRectF, QSize, Qt
from PySide6.QtGui import QColor, QFont, QGuiApplication, QKeySequence, QPainter, QPen
from PySide6.QtWidgets import (QBoxLayout, QComboBox, QFrame, QGridLayout, QHBoxLayout, QPushButton, QScrollArea, QSizePolicy,
                               QVBoxLayout, QWidget)

import qtanim
import qtshim
from qtglass import GlassPanel
from qtshim import Button, Entry, Label, OptionMenu, Slider, Switch

MUTED = "#c7b48f"
ERROR = "#ff9a86"
WARNING = "#ffcf6e"
CREAM = "#e3d8bd"
GOLD_TEXT = "#eab84c"

CONTROL = 190   # px of a control against the right edge
NARROW = 120    # for short choices under long names

# the section titles of c4u_options.py in Spanish
SECTIONS_ES = {
    "Window": "Ventana", "3DS screens": "Pantallas de la 3DS", "Quality": "Calidad", "Performance": "Rendimiento", "Effects": "Efectos",
    "HUD": "HUD de caza", "Hunt information": "Información de caza", "Comforts": "Comodidades", "Input devices": "Dispositivos",
    "Shortcuts": "Atajos", "Extra buttons": "Botones extra", "End of quest": "Fin de misión", "Profile and hosting": "Perfil y anfitrión",
    "Connection": "Conexión", "Advanced": "Avanzado", "Backups": "Copias automáticas", "Cheats": "Trucos", "Game audio": "Audio del juego",
    "Language": "Idioma", "Integration": "Integración", "Graphics card": "Tarjeta gráfica", "Diagnostics": "Diagnóstico",
    "Game files": "Archivos del juego",
}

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


def gpu_choices(gpus, current):
    """[(value of the ini, English, Spanish)] of the graphics cards; `gpus` is [(name, kind)], None while it is being asked."""
    choices = [("", "Automatic", "Automática")]
    for name, kind in gpus or []:
        integrated = kind == "integrated"
        choices.append((name, f"{name} (integrated)" if integrated else name, f"{name} (integrada)" if integrated else name))
    if current and current != "auto" and all(current != value for value, _, _ in choices):
        gone = gpus is not None and not any(current.lower() in name.lower() for name, _ in gpus)
        choices.append((current, f"{current} (not found)" if gone else current, f"{current} (no encontrada)" if gone else current))
    return choices


class InfoDot(QWidget):
    """The small "i" next to an option's name: resting the mouse on it (or on the name) shows the explanation."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedSize(18, 18)
        self.setCursor(Qt.CursorShape.WhatsThisCursor)

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        color = QColor("#f2c968" if self.underMouse() else MUTED)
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


class Line(QWidget):
    """A hairline."""

    def __init__(self, color=QColor(234, 184, 76, 56), parent=None):
        super().__init__(parent)
        self._color = color
        self.setFixedHeight(9)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)

    def paintEvent(self, _event):
        p = QPainter(self)
        p.fillRect(0, self.height() // 2, self.width(), 1, self._color)


def heading(title, tip=None, right=()):
    """The title of a group: small capitals, its ⓘ if it has one, a thin line to the edge and whatever goes at its end."""
    holder = QWidget()
    h = QHBoxLayout(holder)
    h.setContentsMargins(6, 0, 6, 0)
    h.setSpacing(8)
    label = Label(title.upper(), GOLD_TEXT, 9.5, bold=True)
    face = label.font()
    face.setLetterSpacing(QFont.SpacingType.PercentageSpacing, 108)
    label.setFont(face)
    h.addWidget(label)
    if tip:
        dot = InfoDot()
        set_tip(tip, label, dot)
        h.addWidget(dot)
    h.addWidget(Line(), 1)
    for widget in right:
        h.addWidget(widget)
    holder.title = label
    return holder


def make_card(title=None, tip=None, right=()):
    """(block, its layout): a group of the page. (It has no box of its own: the page's one pane holds them all.)"""
    block = QWidget()
    lay = QVBoxLayout(block)
    lay.setContentsMargins(0, 0, 0, 0)
    lay.setSpacing(2)
    if title:
        lay.addWidget(heading(title, tip, right))
        lay.addSpacing(4)
    return block, lay


class Well(QFrame):
    """A darker hollow for a list or a text that scrolls (not a pane of glass)."""

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setPen(QPen(QColor(255, 255, 255, 18), 1))
        p.setBrush(QColor(10, 6, 3, 130))
        p.drawRoundedRect(QRectF(0.5, 0.5, self.width() - 1, self.height() - 1), 10, 10)


class Row(QWidget):
    """One option: a faint band under the mouse joins the name with its control; a click anywhere on a switch's row flips it."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.toggle = None
        self.setMinimumHeight(36)

    def paintEvent(self, _event):
        if self.underMouse() and self.isEnabled():
            p = QPainter(self)
            p.setRenderHint(QPainter.RenderHint.Antialiasing)
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(QColor(255, 255, 255, 12))
            p.drawRoundedRect(QRectF(self.rect()), 8, 8)

    def enterEvent(self, event):
        self.update()
        super().enterEvent(event)

    def leaveEvent(self, event):
        self.update()
        super().leaveEvent(event)

    def mousePressEvent(self, event):
        if self.toggle is not None and event.button() == Qt.MouseButton.LeftButton:
            event.accept()
            return
        super().mousePressEvent(event)

    def mouseReleaseEvent(self, event):
        if self.toggle is not None and event.button() == Qt.MouseButton.LeftButton and self.rect().contains(event.position().toPoint()):
            self.toggle.click()
            return
        super().mouseReleaseEvent(event)


def new_row(spacing=8):
    row = Row()
    h = QHBoxLayout(row)
    h.setContentsMargins(6, 1, 6, 1)
    h.setSpacing(spacing)
    return row, h


class Columns(QWidget):
    """Two columns of groups side by side with a hairline between them; one under the other when they do not both fit."""

    NARROWEST = 760  # px of width: under this, always one column
    GAP = 32

    def __init__(self, left=(), right=(), parent=None):
        super().__init__(parent)
        self._box = QBoxLayout(QBoxLayout.Direction.LeftToRight, self)
        self._box.setContentsMargins(0, 0, 0, 0)
        self._box.setSpacing(self.GAP)
        self._sides = []
        for cards in (left, right):
            side = QWidget()
            column = QVBoxLayout(side)
            column.setContentsMargins(0, 0, 0, 0)
            column.setSpacing(16)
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
        needed = 2 * max(side.minimumSizeHint().width() for side in self._sides) + self.GAP
        fits = self.width() >= max(self.NARROWEST, needed)
        wanted = QBoxLayout.Direction.LeftToRight if fits else QBoxLayout.Direction.TopToBottom
        if wanted != self._box.direction():
            self._box.setDirection(wanted)
            self.updateGeometry()
        super().resizeEvent(event)

    def paintEvent(self, _event):
        if self.side_by_side():
            x = (self._sides[0].geometry().right() + self._sides[1].geometry().left()) // 2
            QPainter(self).fillRect(x, 4, 1, self.height() - 8, QColor(255, 255, 255, 22))


class FitScroll(QScrollArea):
    """A scroll area that asks for the height of what is in it: the pane around it is as tall as its content, up to what there is."""

    def __init__(self, inner, parent=None):
        super().__init__(parent)
        self.setWidgetResizable(True)
        self.setFrameShape(QScrollArea.Shape.NoFrame)
        self.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self.viewport().setAutoFillBackground(False)
        inner.setAutoFillBackground(False)
        self.setWidget(inner)
        inner.installEventFilter(self)

    def content_height(self):
        inner = self.widget()
        lay = inner.layout()
        width = self.viewport().width()
        if lay is not None and lay.hasHeightForWidth() and width > 100:
            return lay.totalHeightForWidth(width)
        return inner.sizeHint().height()

    def sizeHint(self):
        return QSize(super().sizeHint().width(), self.content_height() + 2)

    def minimumSizeHint(self):
        return QSize(super().minimumSizeHint().width(), 80)

    def eventFilter(self, obj, event):
        if obj is self.widget() and event.type() in (QEvent.Type.LayoutRequest, QEvent.Type.Resize):
            self.updateGeometry()
        return super().eventFilter(obj, event)


def scroll_page(inner):
    area = QScrollArea()
    area.setWidgetResizable(True)
    area.setFrameShape(QScrollArea.Shape.NoFrame)
    area.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
    area.viewport().setAutoFillBackground(False)
    inner.setAutoFillBackground(False)
    area.setWidget(inner)
    return area


def sheet_page(inner, bottom):
    """A page: one pane of glass, as tall as it needs, with `inner` scrolling inside it and the `bottom` bar always in sight."""
    page = QWidget()
    outer = QVBoxLayout(page)
    outer.setContentsMargins(0, 0, 0, 0)
    outer.setSpacing(0)
    sheet = GlassPanel("sheet", 16)
    sheet.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Maximum)
    lay = QVBoxLayout(sheet)
    lay.setContentsMargins(14, 14, 8, 8)
    lay.setSpacing(2)
    area = FitScroll(inner)
    lay.addWidget(area)
    lay.addWidget(Line(QColor(255, 255, 255, 22)))
    lay.addWidget(bottom)
    outer.addWidget(sheet)
    outer.addStretch(1)
    outer.setStretch(0, 1000)  # the pane first, up to its own height; what is left over stays empty, with the art in sight
    page.area = area
    page.sheet = sheet
    return page


class KeyCapture(QPushButton):
    """A button that shows a key and, when pressed, takes the next key as the new one (Esc cancels)."""

    def __init__(self, value, on_change, tr, parent=None):
        super().__init__(parent)
        self._tr = tr
        self._value = value
        self._on_change = on_change
        self._waiting = False
        self.setMinimumHeight(30)
        self.setMinimumWidth(110)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFont(qtshim.font(10.5, True))
        self.setStyleSheet(
            "QPushButton { background: rgba(13,8,4,185); color: #fff6e0; border: 1px solid rgba(255,255,255,45); border-radius: 8px; padding: 3px 10px; }"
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
    """Builds the groups of options and keeps their widgets in step with the ini."""

    def __init__(self, schema, store, lang_fn, on_changed=None, *, d3d12=False, frame_generation=()):
        self.schema = schema  # the module c4u_options
        self.store = store    # .get(key) -> str (effective), .set(key, value)
        self.lang = lang_fn
        self.on_changed = on_changed or (lambda key: None)
        self.frame_generation = frame_generation
        self.d3d12 = d3d12
        self.widgets = {}     # key -> (kind, widget)
        self.rows = {}        # key -> row widget (hidden / disabled by depends_on)
        self.gpus = None      # [(name, kind)] once the PC's cards are known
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

    # ---- groups -----------------------------------------------------------------------------------------------------------
    def options_of(self, tab, section=None):
        return [o for o in self.schema.by_tab(tab)
                if o.visible and (section is None or o.section == section)
                and (o.key != "graphics_backend" or self.d3d12)
                and (o.key != "frame_generation" or self.frame_generation)]

    def section_card(self, tab, section):
        """(block, its layout) with every option of that section, in the schema's order."""
        card, lay = make_card(self.section_title(section))
        if section == "Shortcuts":
            self._shortcuts(lay)
            return card, lay
        for opt in self.options_of(tab, section):
            if opt.key == "height":
                continue  # (drawn in the width's row)
            lay.addWidget(self._size_row() if opt.key == "width" else self._row(opt))
        return card, lay

    def grid_card(self, tab, section, columns=2):
        """A group across the whole page for many small options: a grid instead of one long list."""
        card, lay = make_card(self.section_title(section))
        grid = QGridLayout()
        grid.setHorizontalSpacing(Columns.GAP)
        grid.setVerticalSpacing(2)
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
        column.setSpacing(2)
        column.addWidget(row)
        error = Label("", ERROR, 9.5)
        error.setWordWrap(True)
        error.setAlignment(Qt.AlignmentFlag.AlignRight)
        error.setContentsMargins(0, 0, 6, 0)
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
        w.setMinimumHeight(31)
        w.currentIndexChanged.connect(lambda _i, k=key: self._changed(k))
        return w

    def _text_box(self, key, width):
        w = Entry("", width, height=31)
        w.setText(self.store.get(key))
        w.editingFinished.connect(lambda k=key: self._changed(k))
        return w

    def _row(self, opt, compact=False):
        key = opt.key
        row, h = new_row()
        current = self.store.get(key)
        text = self.help_of(opt)
        self.rows[key] = row
        name, tipped = self._name(opt)
        h.addWidget(name, 1)

        if opt.kind == "bool":
            w = Switch("", lambda k=key: self._changed(k))
            w.setAccessibleName(self.label_of(opt))
            self._set_toggle(w, current == "on")
            h.addWidget(w)
            row.toggle = w
            self.widgets[key] = ("bool", w)
        elif key == "display":
            choices, shown = display_choices(len(QGuiApplication.screens()), current)
            w = self._combo(key, choices, shown, CONTROL)
            h.addWidget(w)
            self.widgets[key] = ("display", w)
        elif key == "gpu":
            current = "" if current == "auto" else current
            w = self._combo(key, gpu_choices(self.gpus, current), current, CONTROL + 50)
            h.addWidget(w)
            self.widgets[key] = ("gpu", w)
        elif opt.kind == "choice":
            narrow = key in ("kick", "target", "skip_end", "skip_end_hold")  # (short choices under long names)
            w = self._combo(key, opt.choices, current, NARROW if compact or narrow else CONTROL)
            h.addWidget(w)
            self.widgets[key] = ("choice", w)
        elif opt.kind == "int" and (opt.max - opt.min) // (opt.step or 1) <= 400:
            step, lo, hi = opt.step or 1, opt.min, opt.max
            w = Slider(0, max(1, (hi - lo) // step))
            w.setFixedWidth(CONTROL - 54)
            value_label = Label("", "#fff6e0", 10.5)
            value_label.setFixedWidth(46)
            value_label.setAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)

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
            h.addWidget(w)
            h.addWidget(value_label)
            self.widgets[key] = ("int", (w, lo, step))
        elif opt.kind == "int":  # a wide range (a port): a number box, not a slider
            w = self._text_box(key, 96)
            h.addWidget(w)
            self.widgets[key] = ("number", w)
        elif opt.kind == "padbutton":
            w = self._combo(key, PAD_CHOICES, current, CONTROL)
            h.addWidget(w)
            self.widgets[key] = ("padbutton", w)
        elif opt.kind == "key":
            w = KeyCapture(current, lambda v, k=key: self._changed(k), self.tr)
            h.addWidget(w)
            self.widgets[key] = ("key", w)
        else:  # text
            w = self._text_box(key, CONTROL + 20)
            h.addWidget(w)
            self.widgets[key] = ("text", w)
        self._explain(key, text, w, *tipped)
        if self.widgets[key][0] in ("text", "number"):
            return self._with_error(row, key)
        return row

    def _size_row(self):
        """The window's width and height in one row."""
        row, h = new_row()
        label = Label(self.tr("Window size", "Tamaño de la ventana"), CREAM, 10.5)
        name = with_tip(label, "")
        h.addWidget(name, 1)
        boxes = {}
        for key in ("width", "height"):
            boxes[key] = self._text_box(key, 82)
            self.widgets[key] = ("number", boxes[key])
        h.addWidget(boxes["width"])
        h.addWidget(Label("×", MUTED, 11))
        h.addWidget(boxes["height"])
        for key, box in boxes.items():
            if key == "width":
                self._explain(key, self.tr("Initial width and height of the window when not in fullscreen.",
                                           "Ancho y alto iniciales de la ventana cuando no está en pantalla completa."),
                              box, label, name.findChild(InfoDot))
            else:
                self._explain(key, self.help_of(self.schema.by_key(key)), box)
        return self._with_error(row, "width", "height")

    def _shortcuts(self, lay):
        """A table: the action, its keyboard key and its controller button."""
        grid = QGridLayout()
        grid.setContentsMargins(6, 0, 6, 0)
        grid.setHorizontalSpacing(8)
        grid.setVerticalSpacing(5)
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
            pad = self._combo(pad_option, PAD_CHOICES, self.store.get(pad_option), 138)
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
        if kind in ("choice", "padbutton", "display", "gpu"):
            return str(w.get())
        if kind == "int":
            slider, lo, step = w
            return str(lo + slider.value() * step)
        if kind == "key":
            return w.get()
        return w.text().strip()

    def _refill(self, w, choices, shown):
        w.blockSignals(True)
        w.clear()
        for item, en, es in choices:
            w.addItem(es if self.lang() == "es" else en, item)
        w.set(shown)
        w.blockSignals(False)

    def set_gpus(self, gpus):
        """The PC's graphics cards are known now."""
        self.gpus = gpus
        if "gpu" in self.widgets:
            self.write("gpu", self.store.get("gpu"))

    def write(self, key, value):
        """Shows `value` in the widget of `key` (without writing it again)."""
        kind, w = self.widgets[key]
        self._quiet = True
        try:
            if kind == "bool":
                self._set_toggle(w, value == "on")
            elif kind == "display":
                choices, shown = display_choices(len(QGuiApplication.screens()), value)
                self._refill(w, choices, shown)
            elif kind == "gpu":
                value = "" if value == "auto" else value
                self._refill(w, gpu_choices(self.gpus, value), value)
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

    def apply(self, values):
        """Sets several options at once (a graphics profile): only what differs is written."""
        for key, value in values.items():
            if self.store.get(key) != value:
                self.store.set(key, value)
                if key in self.widgets:
                    self.write(key, value)
        self.refresh_dependencies()
        self.on_changed("*")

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
            if key == "frame_generation":
                backend = self.store.get("graphics_backend") if self.d3d12 else "vulkan"
                row.setEnabled(backend in self.frame_generation)
                continue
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
                if self.store.get(key) != default:
                    self.store.set(key, default)
                self.write(key, default)
        self.refresh_dependencies()
        self.on_changed("*")

    def reset_tab(self, tab):
        self.reset([opt.key for opt in self.schema.by_tab(tab)])

    def reset_button(self, tab, confirm, also=None, also_says=""):
        """The page's "restore" button; `confirm(text) -> bool` is asked first. `also()` restores what else the page has."""
        def ask():
            count = len(self.options_of(tab))
            text = self.tr(f"Put the {count} options of this page back to their default values?",
                           f"¿Volver a los valores por defecto las {count} opciones de esta página?")
            if also_says:
                text += "\n\n" + also_says
            if confirm(text):
                self.reset_tab(tab)
                if also is not None:
                    also()

        button = Button(self.tr("Restore this page", "Restaurar esta página"), "default", ask, height=28, size=9.5)
        button.setObjectName("reset_page")
        return button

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
