# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
# The window is the one of the author's other launcher project (mh3u_launcher_qt.py) in this project's palette; the pages are new.
"""Caravan4URecomp launcher: edits Caravan4URecomp.ini (every option of the in-game menu, and the ones that only apply when the game
starts), starts the game and updates the files of the package. What it does lives in c4u_logic.py; the pages of options are made by
c4u_form.py from the schema (c4u_options.py)."""

import os
import queue
import re
import subprocess
import sys
import threading
import webbrowser

from PySide6.QtCore import QEvent, QTimer, Qt
from PySide6.QtCore import QRectF
from PySide6.QtGui import QColor, QIcon, QLinearGradient, QPainter, QPainterPath, QPixmap
from PySide6.QtWidgets import QApplication, QBoxLayout, QGridLayout, QHBoxLayout, QInputDialog, QSizePolicy, QVBoxLayout, QWidget

import qtanim
import qtglass
import qtmenu
import qtshim
import qttitle
import winfx
import c4u_logic
from c4u_form import WARNING, Columns, OptionsForm, make_card, scroll_page, set_tip, with_tip
from c4u_logic import APP_NAME, C4ULogic, get_assets_dir
from qtglass import BackdropWidget, GlassPanel
from qtshim import Button, Label, LogBox, OptionMenu, ProgressBar, Switch, TabView

try:  # the two modules of the work packages LA01 / LA02
    import c4u_ini
    import c4u_mods
    import c4u_options
except Exception as e:  # pragma: no cover - a launcher without them cannot edit the ini
    c4u_ini = c4u_options = None
    print(f"launcher: options module missing: {e}")
try:
    import c4u_updater
except Exception:  # pragma: no cover
    c4u_updater = None

REPO_URL = "https://github.com/G30vamv/Caravan4URecomp"

CREAM = "#e3d8bd"
MUTED = "#c7b48f"
GOLD_TEXT = "#eab84c"
BLUE = "#35c6dd"

STYLE = """
* { font-family: "Segoe UI"; }
QToolTip { background: #1a1208; color: #e3d8bd; border: 1px solid #5a4128; padding: 4px; }
QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: rgba(200,150,80,110); border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: rgba(212,146,42,200); }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QLineEdit { background: rgba(13,8,4,185); color: #fff6e0; border: 1px solid rgba(255,255,255,45);
            border-radius: 9px; padding: 4px 10px; selection-background-color: #1f9db8; }
QLineEdit:focus { border: 1px solid #d4922a; }
QComboBox { background: rgba(13,8,4,185); color: #fff6e0; border: 1px solid rgba(255,255,255,45);
            border-radius: 9px; padding: 4px 34px 4px 10px; }
QComboBox:hover { border: 1px solid #d4922a; }
QComboBox::drop-down { border: none; width: 0; }
QComboBox QAbstractItemView { background: #1a1208; color: #e3d8bd; border: 1px solid #5a4128;
            selection-background-color: #b8791e; selection-color: #fff6e0; outline: none; }
QSlider::groove:horizontal { height: 6px; background: rgba(13,8,4,200); border-radius: 3px; }
QSlider::sub-page:horizontal { background: #1f9db8; border-radius: 3px; }
QSlider::handle:horizontal { background: #eab84c; width: 16px; margin: -6px 0; border-radius: 8px; }
QSlider::handle:horizontal:hover { background: #f2c968; }
QPlainTextEdit#log { background: rgba(10,6,3,205); color: #f0e4c0; border: 1px solid rgba(255,255,255,40);
            border-radius: 10px; padding: 6px; selection-background-color: #1f9db8; }
QMessageBox, QDialog { background: #26170a; }
QMessageBox QLabel { color: #e3d8bd; }
QMessageBox QPushButton { background: #3a2a18; color: #fff6e0; border: 1px solid rgba(255,255,255,40);
            border-radius: 8px; padding: 6px 18px; min-width: 70px; }
QMessageBox QPushButton:hover { background: #b8791e; }
"""

# the pages (tab key of the schema -> English, Spanish); "play" is the first one and has no options
PAGES = [
    ("play", "Play", "Jugar"),
    ("graphics", "Graphics", "Gráficos"),
    ("game", "Game", "Juego"),
    ("controls", "Controls", "Controles"),
    ("online", "Online", "En línea"),
    ("saves", "Saves", "Partidas"),
    ("mods", "Mods", "Mods"),
    ("system", "System", "Sistema"),
]


class Window(QWidget):
    def __init__(self, app):
        super().__init__()
        self._app = app
        self.setWindowFlags(
            Qt.WindowType.Window | Qt.WindowType.FramelessWindowHint | Qt.WindowType.WindowMinMaxButtonsHint | Qt.WindowType.WindowSystemMenuHint
        )
        qttitle.install_grips(self)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        qttitle.place_grips(self)
        if hasattr(self._app, "fit_header"):
            self._app.fit_header()

    def changeEvent(self, event):
        super().changeEvent(event)
        if event.type() == QEvent.Type.ActivationChange and self.isActiveWindow() and hasattr(self._app, "reload_settings"):
            self._app.reload_settings()
        if event.type() == QEvent.Type.WindowStateChange and bool(event.oldState() & Qt.WindowState.WindowMinimized) and not self.isMinimized():
            qtanim.fade_window_in(self, 170)
        if hasattr(self._app, "titlebar"):
            self._app.titlebar.sync()
            qttitle.place_grips(self)

    def closeEvent(self, event):
        self._app.on_app_close()
        event.accept()
        # Closing the window ends the launcher. Qt does that by itself when no other window of the program is left, but a window that is
        # still alive (a menu, a tip, a fade) kept one process running with no window at all (seen on Windows): quit now, and if the
        # loop has not ended in two seconds, leave anyway (everything that had to be saved was, in on_app_close).
        QApplication.quit()
        threading.Timer(2.0, lambda: os._exit(0)).start()


class ArtPanel(GlassPanel):
    """The header: the port's art on the left, scaled (to ART_WIDTH wide, showing the middle of it vertically), fading out into the
    glass with no visible edge; a soft dark veil over the fading part keeps the text on top readable."""

    ART_WIDTH = 520   # px the picture takes
    TOP_CUT = 0.12    # the share of the scaled picture's height cut at the top (the rest of the cut goes at the bottom)

    def __init__(self, art_path, level="card", radius=20, parent=None):
        super().__init__(level, radius, parent)
        self._source = QPixmap(art_path) if art_path and os.path.exists(art_path) else None
        self._radius = radius
        self._cache = None
        self._cache_key = None
        self.on_resize = None

    def resizeEvent(self, event):
        super().resizeEvent(event)
        if self.on_resize:
            self.on_resize()

    def art_width(self, height=None):
        return self.ART_WIDTH if self._source is not None and not self._source.isNull() else 0

    def _scaled(self):
        dpr = self.devicePixelRatioF()
        key = (self.height(), dpr)
        if key != self._cache_key:
            w = int(self.ART_WIDTH * dpr)
            h = int(self.height() * dpr)
            pic = self._source.scaledToWidth(w, Qt.TransformationMode.SmoothTransformation)
            top = int(pic.height() * self.TOP_CUT)
            top = max(0, min(top, pic.height() - h))
            out = QPixmap(w, h)
            out.fill(Qt.GlobalColor.transparent)
            p = QPainter(out)
            p.drawPixmap(0, -top, pic)
            # a dark veil that grows towards the right, where the text goes
            veil = QLinearGradient(0, 0, w, 0)
            veil.setColorAt(0.0, QColor(10, 6, 3, 0))
            veil.setColorAt(0.40, QColor(10, 6, 3, 0))
            veil.setColorAt(0.75, QColor(10, 6, 3, 120))
            veil.setColorAt(1.0, QColor(10, 6, 3, 170))
            p.fillRect(out.rect(), veil)
            # then the whole thing fades out into the glass, slowly, to nothing at the right edge
            fade = QLinearGradient(0, 0, w, 0)
            for pos, alpha in ((0.0, 255), (0.40, 255), (0.55, 235), (0.68, 190), (0.80, 120), (0.91, 45), (1.0, 0)):
                fade.setColorAt(pos, QColor(0, 0, 0, alpha))
            p.setCompositionMode(QPainter.CompositionMode.CompositionMode_DestinationIn)
            p.fillRect(out.rect(), fade)
            p.end()
            out.setDevicePixelRatio(dpr)
            self._cache, self._cache_key = out, key
        return self._cache

    def paint_extra(self, p):
        if self._source is None or self._source.isNull():
            return
        clip = QPainterPath()
        clip.addRoundedRect(QRectF(self.rect()), self._radius, self._radius)
        p.save()
        p.setClipPath(clip)
        p.drawPixmap(0, 0, self._scaled())
        p.restore()


def has_textures_to_convert(folder):
    """Whether the folder (or a folder inside it) holds a texture file the converter reads; the converted archive is not one."""
    for _root, _dirs, files in os.walk(folder):
        if any(name.lower().endswith((".png", ".dds", ".ktx")) for name in files):
            return True
    return False


class IniStore:
    """The values of the ini: what the file says plus the game's defaults. Every `set` is written at once."""

    def __init__(self, path):
        self.path = path
        self.values = {}
        self.on_error = None  # told (the exception) when a change could not be saved
        self.reload()

    def reload(self):
        """Reads the file again; True when something is different. A file that cannot be read now (or is empty for a moment
        while another program writes it) leaves the values as they were."""
        if not c4u_ini:
            return False
        try:
            values = c4u_ini.load(self.path)
        except OSError:
            return False
        if not values and self.values and os.path.exists(self.path):
            return False
        different = values != self.values
        self.values = values
        return different

    def get(self, key):
        if key in self.values:
            return self.values[key]
        try:
            return c4u_options.by_key(key).default
        except Exception:
            return ""

    def set(self, key, value):
        """Writes this one key over what the file says now (not over what was read before)."""
        if not c4u_ini:
            self.values[key] = value
            return
        try:
            self.values = c4u_ini.update(self.path, {key: value}, self.values)
        except OSError as e:
            if self.on_error is None:
                raise
            self.on_error(e)


class C4ULauncherApp(C4ULogic):
    def __init__(self, qapp):
        recovered = self._recover_update()  # (before anything is read: the version and the program's files may change back)
        super().__init__()
        self.qapp = qapp
        if recovered:
            QTimer.singleShot(900, lambda: self._tell_recovered(recovered))
        self.assets_dir = get_assets_dir()
        self.store = IniStore(self.ini_path)
        self.store.on_error = self._settings_not_saved
        self.ui_queue = queue.Queue()
        qtanim.set_user_choice(self.config.get("animations", True))
        self.update_info = None
        self._busy_update = False

        self.window = Window(self)
        self.window.setWindowTitle(f"{APP_NAME} {self.version}")
        icon_path = os.path.join(self.assets_dir, "caravan4u.ico")
        if os.path.exists(icon_path):
            self.window.setWindowIcon(QIcon(icon_path))
        area = qapp.primaryScreen().availableGeometry()
        width, height = min(1120, area.width()), min(800, area.height())
        self.window.setMinimumSize(min(940, width), min(660, height))
        self.window.resize(width, height)
        qtshim.center_on_primary(self.window)
        qtshim.set_main_window(self.window)

        self.acrylic = bool(self.config.get("acrylic", False)) and winfx.acrylic_available()
        if self.acrylic:
            self.window.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.backdrop = BackdropWidget(None, self.window, opacity=0.50 if self.acrylic else 1.0)
        qtglass.SEE_THROUGH = self.acrylic
        outer = QVBoxLayout(self.window)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.addWidget(self.backdrop)
        self.form = OptionsForm(c4u_options, self.store, self.language, self._option_changed) if c4u_options else None
        self.build_ui()

        self.poll = QTimer()
        self.poll.timeout.connect(self._process_ui_queue)
        self.poll.start(60)
        self.log_timer = QTimer()
        self.log_timer.timeout.connect(self.refresh_log)
        self.log_timer.start(1500)
        self._library_state = "unknown"
        self.refresh_status()
        self.check_library()
        if c4u_updater:
            threading.Thread(target=self._prune, daemon=True).start()
            if self.config.get("auto_check_updates", True):
                QTimer.singleShot(3500, lambda: self.check_for_updates(silent=True))

    # ---- helpers -----------------------------------------------------------------------------------------------------------
    def tr(self, en, es):
        return es if self.language() == "es" else en

    def show(self):
        screen_index = os.environ.get("C4U_SCREEN")  # tests: open on another screen than the main one
        if screen_index and screen_index.isdigit() and int(screen_index) < len(self.qapp.screens()):
            g = self.qapp.screens()[int(screen_index)].geometry()
            self.window.move(g.x() + 80, g.y() + 60)
        self.window.show()
        winfx.style_window(self.window.winId(), self.acrylic)

    def after(self, ms, fn):
        if threading.current_thread() is threading.main_thread():
            QTimer.singleShot(ms, fn)
        else:
            self.ui_queue.put(("call", (ms, fn)))

    def _prune(self):
        try:
            c4u_updater.prune_backups(self.base_dir)
        except Exception:
            pass

    def _process_ui_queue(self):
        try:
            while not self.ui_queue.empty():
                kind, data = self.ui_queue.get_nowait()
                if kind == "call":
                    ms, fn = data
                    QTimer.singleShot(ms, fn)
                elif kind == "update_state":
                    self._set_update_status(data)
                elif kind == "update_available":
                    self._show_update(data)
                elif kind == "progress":
                    self.progress.set(data)
                elif kind == "convert_progress":
                    self.convert_bar.set(data)
                elif kind == "convert_state":
                    self.lbl_convert.setText(data)
                    self.lbl_convert.setVisible(bool(data))
                elif kind == "game_exit":
                    self._game_exited(data)
                elif kind == "library_status":
                    if data != self._library_state:  # (a second refresh with nothing new made the page flicker)
                        self._library_state = data
                        self.refresh_status()
                elif kind == "info":
                    qtshim.messagebox.showinfo(*data)
                elif kind == "error":
                    qtshim.messagebox.showerror(*data)
        except Exception as e:  # pragma: no cover
            print(f"UI queue error: {e}")

    # ---- window ------------------------------------------------------------------------------------------------------------
    def build_ui(self):
        root = QVBoxLayout(self.backdrop)
        root.setContentsMargins(0, 0, 0, 0)
        root.setSpacing(0)
        icon_path = os.path.join(self.assets_dir, "caravan4u.ico")
        self.titlebar = qttitle.TitleBar(self.window, f"{APP_NAME} {self.version}", icon_path if os.path.exists(icon_path) else None)
        root.addWidget(self.titlebar)
        self._build_menu()

        content = QWidget()
        content_lay = QVBoxLayout(content)
        content_lay.setContentsMargins(20, 2, 20, 12)
        content_lay.setSpacing(12)
        root.addWidget(content, 1)
        self.header = self.create_header()
        content_lay.addWidget(self.header)

        self.tabview = TabView()
        content_lay.addWidget(self.tabview, 1)
        builders = {
            "play": self.setup_tab_play, "graphics": self.setup_tab_graphics, "game": self.setup_tab_game,
            "controls": self.setup_tab_controls, "online": self.setup_tab_online, "saves": self.setup_tab_saves,
            "mods": self.setup_tab_mods, "system": self.setup_tab_system,
        }
        self._tab_names = {}
        for key, en, es in PAGES:
            name = self.tr(en, es)
            self.tabview.add(name, builders[key]())
            self._tab_names[key] = name.strip()
        if self.form is not None:
            self.form.refresh_dependencies()
        self.tabview.changed.connect(lambda name: self._set_header_compact(name != self._tab_names["play"]))
        self.tabview.animate = True
        self.footer = self.create_footer()
        content_lay.addWidget(self.footer)

    def _build_menu(self):
        self.menu = qtmenu.SettingsMenu(self.window)
        gear = self.titlebar.btn_menu

        def closed():
            gear.menu_open = False
            gear.update()

        self.menu.on_hidden = closed
        self.menu.add_action(self.tr("Check for updates now", "Buscar actualizaciones ahora"), lambda: self.check_for_updates(False))
        self.menu.add_action(self.tr("Project page", "Página del proyecto"), lambda: webbrowser.open(REPO_URL))
        self.menu.add_action(self.tr("Launcher settings", "Ajustes del launcher"),
                             lambda: self.tabview.set(self._tab_names.get("system", "")))
        gear.clicked.connect(self.open_menu)

    def open_menu(self):
        if self.menu.isVisible():
            self.menu.close()
            return
        if qtanim.popup_just_closed():
            return
        self.titlebar.btn_menu.menu_open = True
        self.titlebar.btn_menu.update()
        self.menu.popup_below(self.titlebar.btn_menu)

    def on_language_changed(self, value):
        self.config["ui_language"] = value if value in ("es", "en") else "auto"
        self.save_config()
        qtshim.messagebox.showinfo(
            "Caravan4URecomp",
            "Language changed. It applies the next time you open the launcher.\n\nIdioma cambiado. Se aplica la próxima vez que abras el launcher.",
        )

    def on_animations_toggled(self):
        on = bool(self.sw_animations.get())
        self.config["animations"] = on
        self.save_config()
        qtanim.set_user_choice(on)
        glow = getattr(self, "_glow", None)
        if glow:
            glow.refresh()

    def on_acrylic_toggled(self):
        self.config["acrylic"] = bool(self.sw_acrylic.get())
        self.save_config()
        qtshim.messagebox.showinfo(self.tr("Acrylic effect", "Efecto Acrylic"),
                                   self.tr("The change applies the next time you open the launcher.", "El cambio se aplicará la próxima vez que abras el launcher."))

    def on_auto_updates_toggled(self):
        self.config["auto_check_updates"] = bool(self.sw_auto_updates.get())
        self.save_config()

    def on_minimize_toggled(self):
        self.config["minimize_on_play"] = bool(self.sw_minimize.get())
        self.save_config()

    # ---- header: whole on the Play page, a thin strip on the others (the options need the height) ---------------------------------
    HEADER_FULL = 170
    HEADER_COMPACT = 64

    def create_header(self):
        header = ArtPanel(os.path.join(self.assets_dir, "header.jpg"), "card", 20)
        header.setFixedHeight(self.HEADER_FULL)
        lay = QHBoxLayout(header)
        lay.setSpacing(16)
        self._header_lay = lay
        self._header_compact = False
        text = QVBoxLayout()
        text.setSpacing(4)
        text.addStretch(1)
        self._title = Label("CARAVAN4URECOMP", "#f2b94b", 24, bold=True, family="Georgia")
        text.addWidget(self._title)
        self._subtitles = [Label(self.tr("Monster Hunter 4 Ultimate for Windows", "Monster Hunter 4 Ultimate para Windows"), "#e2d2a6", 11.5),
                           Label(self.tr("Native, no emulator", "Nativo, sin emulador"), "#c7b48f", 10.5)]
        for line in self._subtitles:
            text.addWidget(line)
        text.addStretch(1)
        lay.addLayout(text, 1)

        badge = GlassPanel("inset", 14)
        blay = QBoxLayout(QBoxLayout.Direction.TopToBottom, badge)
        blay.setSpacing(4)
        self._badge_lay = blay
        self._version_label = Label(self.tr(f"Version {self.version}", f"Versión {self.version}"), GOLD_TEXT, 10, bold=True)
        self._version_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.btn_update = Button(self.tr("Check for updates", "Buscar actualizaciones"), "teal", self.on_update_button, width=200, height=30, size=10)
        self.lbl_update_status = Label("", MUTED, 9.5)
        self.lbl_update_status.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.lbl_update_status.setWordWrap(True)
        self.lbl_update_status.setFixedWidth(200)
        self.progress = ProgressBar(8)
        self.progress.setVisible(False)
        blay.addWidget(self._version_label)
        blay.addWidget(self.btn_update)
        blay.addWidget(self.lbl_update_status)
        blay.addWidget(self.progress)
        badge.setSizePolicy(QSizePolicy.Policy.Maximum, QSizePolicy.Policy.Preferred)
        lay.addWidget(badge, 0, Qt.AlignmentFlag.AlignVCenter)  # its own size, centred (the pane is taller than it)
        header.on_resize = self._place_header
        return header

    def _place_header(self):
        compact = self._header_compact
        width = self.header.width() if hasattr(self, "header") else 1080
        art = ArtPanel.ART_WIDTH if self.assets_dir else 0
        # the text starts over the faded part of the picture, further left when the window is narrow so the title is never cut
        left = max(190, min(art - 110 if compact else art - 150, width - (580 if compact else 640)))
        self._header_lay.setContentsMargins(left, 6 if compact else 14, 14 if compact else 18, 6 if compact else 14)
        self._badge_lay.setContentsMargins(12, 4 if compact else 8, 12, 4 if compact else 8)

    def _set_update_status(self, text):
        self.lbl_update_status.setText(text)
        # in the thin header an empty line would only widen the box
        self.lbl_update_status.setVisible(bool(text) or not self._header_compact)

    def _full_header_height(self):
        return self.HEADER_FULL if self.window.height() >= 720 else 136  # (a short window: the Play page needs the room)

    def fit_header(self):
        if hasattr(self, "_header_compact") and not self._header_compact:
            self.header.setFixedHeight(self._full_header_height())

    def _set_header_compact(self, compact):
        if compact == self._header_compact:
            return
        self._header_compact = compact
        self.header.setFixedHeight(self.HEADER_COMPACT if compact else self._full_header_height())
        self._title.setFont(qtshim.font(15 if compact else 24, True, "Georgia"))
        for line in self._subtitles:
            line.setVisible(not compact)
        self._badge_lay.setDirection(QBoxLayout.Direction.LeftToRight if compact else QBoxLayout.Direction.TopToBottom)
        self._badge_lay.setSpacing(10 if compact else 4)
        self.progress.setFixedWidth(110 if compact else 200)
        self._set_update_status(self.lbl_update_status.text())
        self._place_header()

    def create_footer(self):
        footer = QWidget()
        lay = QHBoxLayout(footer)
        lay.setContentsMargins(6, 0, 6, 0)
        lay.addWidget(Label(self.tr("Modified version of 4u-native by khorne-hub • GPL-3.0 • no game files included",
                                    "Versión modificada de 4u-native de khorne-hub • GPL-3.0 • no incluye archivos del juego"), MUTED, 9.5))
        lay.addStretch(1)
        lay.addWidget(Label("G30vamv and the Caravan4URecomp contributors", CREAM, 9.5, bold=True))
        return footer

    # ---- page: play --------------------------------------------------------------------------------------------------------
    def setup_tab_play(self):
        page = QWidget()
        lay = QVBoxLayout(page)
        lay.setContentsMargins(4, 4, 4, 4)
        lay.setSpacing(12)

        status = GlassPanel("card", 16)
        sg = QGridLayout(status)
        sg.setContentsMargins(18, 12, 18, 12)
        sg.setHorizontalSpacing(12)
        sg.setVerticalSpacing(6)
        sg.addWidget(Label(self.tr("GAME:", "JUEGO:"), None, 11, bold=True), 0, 0)
        self.lbl_state = Label("", GOLD_TEXT, 11, bold=True)
        sg.addWidget(self.lbl_state, 0, 1)
        sg.addWidget(Label(self.tr("SUMMARY:", "RESUMEN:"), None, 10.5, bold=True), 1, 0, Qt.AlignmentFlag.AlignTop)
        self.lbl_summary = Label("", CREAM, 10.5, bold=True)
        self.lbl_summary.setWordWrap(True)
        sg.addWidget(self.lbl_summary, 1, 1)
        sg.setColumnStretch(1, 1)
        lay.addWidget(status)

        # shown only when the code library has to be made again (the tools of this version changed it: new hooks or tables)
        self.card_recompile = GlassPanel("inset", 14)
        rl = QHBoxLayout(self.card_recompile)
        rl.setContentsMargins(16, 10, 16, 10)
        self.lbl_recompile = Label("", CREAM, 10.5)
        self.lbl_recompile.setWordWrap(True)
        rl.addWidget(self.lbl_recompile, 1)
        self.btn_recompile = Button("", "gold", self.on_recompile, height=40, size=11)
        rl.addWidget(self.btn_recompile)
        self.card_recompile.setVisible(False)
        lay.addWidget(self.card_recompile)

        self.btn_play = Button("", "gold", self.on_play, height=58, size=16)
        self.btn_play.setMinimumWidth(460)
        lay.addWidget(self.btn_play, 0, Qt.AlignmentFlag.AlignHCenter)
        self._glow = qtanim.Glow(self.btn_play, self._glow_allowed)

        row = QHBoxLayout()
        row.setSpacing(12)
        actions, al = make_card(self.tr("Folders", "Carpetas"))
        al.addWidget(Button(self.tr("Program folder", "Carpeta del programa"), "default", lambda: self.open_folder_or_tell(self.base_dir)))
        al.addWidget(Button(self.tr("Saves folder", "Carpeta de partidas"), "default",
                            lambda: self.open_folder_or_tell(self.save_dirs(self.store.values)[0])))
        al.addStretch(1)
        row.addWidget(actions, 1)

        logcard = GlassPanel("card", 16)
        ll = QVBoxLayout(logcard)
        ll.setContentsMargins(18, 12, 18, 14)
        ll.setSpacing(8)
        head = QHBoxLayout()
        head.addWidget(Label(self.tr("GAME LOG (LAST LINES)", "REGISTRO DEL JUEGO (ÚLTIMAS LÍNEAS)"), GOLD_TEXT, 10, bold=True), 1)
        head.addWidget(Button(self.tr("Copy", "Copiar"), "default", self.on_log_copy, height=26, size=9.5))
        head.addWidget(Button(self.tr("Open file", "Abrir archivo"), "default", self.on_log_open, height=26, size=9.5))
        ll.addLayout(head)
        self.txt_log = LogBox(56)
        # (its preferred height is not asked for: on a short window it takes what is left instead of making the page scroll)
        self.txt_log.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Ignored)
        self.txt_log.setPlaceholderText(self.tr("No log yet: it appears when you start the game.", "Todavía no hay registro: aparece al abrir el juego."))
        ll.addWidget(self.txt_log, 1)
        row.addWidget(logcard, 3)
        lay.addLayout(row, 1)
        return scroll_page(page)  # (a window too short for it scrolls: the cards are never squeezed into each other)

    def _glow_allowed(self):
        w = self.window
        return (qtanim.enabled() and not self.is_running() and self.btn_play.isEnabled() and w.isVisible() and w.isActiveWindow()
                and not w.isMinimized() and self.tabview.current() == self._tab_names.get("play"))

    def on_log_copy(self):
        text = self.tail_log(200)
        if text:
            self.qapp.clipboard().setText(text)

    def on_log_open(self):
        try:
            os.startfile(self.log_path)  # noqa: S606 - Windows only, like the whole launcher
        except (OSError, AttributeError):
            qtshim.messagebox.showinfo("Caravan4URecomp", self.tr("There is no log yet.", "Todavía no hay registro."))

    def open_folder_or_tell(self, path, why=""):
        if not self.open_folder(path):
            text = why or self.tr("That folder is not there yet:", "Esa carpeta todavía no existe:")
            qtshim.messagebox.showinfo("Caravan4URecomp", f"{text}\n{path}")

    # ---- the pages of options ----------------------------------------------------------------------------------------------------
    def _cards(self, tab, *sections):
        return [self.form.section_card(tab, section)[0] for section in sections] if self.form is not None else []

    def _confirm(self, text):
        return qtshim.messagebox.askyesno("Caravan4URecomp", text)

    def _page(self, left, right, wide=(), reset=None):
        """A page: two columns of cards, then the wide ones, then the reset button of `reset` and what saving means."""
        inner = QWidget()
        lay = QVBoxLayout(inner)
        lay.setContentsMargins(4, 4, 10, 4)
        lay.setSpacing(12)
        lay.addWidget(Columns(left, right))
        for card in wide:
            lay.addWidget(card)
        bottom = QHBoxLayout()
        bottom.setSpacing(14)
        if reset and self.form is not None:
            bottom.addWidget(self.form.reset_button(reset, self._confirm))
        note = Label(self.tr("Changes are saved at once (the same file the in-game menu, F1, uses) and apply when you start the game.",
                             "Los cambios se guardan al instante (en el mismo archivo que usa el menú F1) y valen al abrir el juego."), MUTED, 9.5)
        note.setWordWrap(True)
        bottom.addWidget(note, 1)
        lay.addLayout(bottom)
        lay.addStretch(1)
        return scroll_page(inner)

    def _note_card(self, text):
        card, lay = make_card()
        note = Label(text, CREAM, 10)
        note.setWordWrap(True)
        lay.addWidget(note)
        return card

    def setup_tab_graphics(self):
        left = self._cards("graphics", "Window", "3DS screens")
        right, wide = [], []
        # HD textures: the folder and the converter live with the options that use them
        if self.form is not None:
            quality, lay = self.form.section_card("graphics", "Quality")
        else:
            quality, lay = make_card(self.tr("Quality", "Calidad"))
        buttons = QHBoxLayout()
        buttons.setSpacing(8)
        buttons.addWidget(Button(self.tr("HD textures folder", "Carpeta de texturas"), "default", self.open_textures, height=32, size=10))
        convert = Button(self.tr("Convert HD textures", "Convertir texturas HD"), "default", self.on_convert_textures, height=32, size=10)
        set_tip(self.tr("Makes one file out of the PNG pack: it loads faster and takes less video memory. Your PNG files are not touched.",
                        "Une el pack de PNG en un solo archivo: carga más rápido y usa menos memoria de vídeo. Tus PNG no se tocan."), convert)
        buttons.addWidget(convert)
        buttons.addStretch(1)
        lay.addLayout(buttons)
        self.lbl_convert = Label("", GOLD_TEXT, 9.5)
        self.lbl_convert.setWordWrap(True)
        self.lbl_convert.setVisible(False)
        self.convert_bar = ProgressBar(8)
        self.convert_bar.setVisible(False)
        lay.addWidget(self.lbl_convert)
        lay.addWidget(self.convert_bar)
        right.append(quality)
        right += self._cards("graphics", "Performance")
        if self.form is not None:
            wide.append(self.form.grid_card("graphics", "Effects", 3)[0])
        return self._page(left, right, wide, reset="graphics")

    def setup_tab_game(self):
        return self._page(self._cards("game", "HUD"), self._cards("game", "Hunt information", "Comforts"), reset="game")

    def setup_tab_controls(self):
        mapping = self._note_card(self.tr("To change which key or button is each 3DS button, open the in-game menu: F1 → Controls.",
                                          "Para cambiar qué tecla o botón es cada botón de la 3DS, usa el menú del juego: F1 → Controles."))
        return self._page(self._cards("controls", "Input devices", "Shortcuts"),
                          self._cards("controls", "Extra buttons", "End of quest") + [mapping], reset="controls")

    def setup_tab_online(self):
        return self._page(self._cards("online", "Profile and hosting"), self._cards("online", "Connection", "Advanced"), reset="online")

    # ---- page: saves -------------------------------------------------------------------------------------------------------
    def setup_tab_saves(self):
        card, cl = make_card(self.tr("Your saves", "Tus partidas"))
        self.lbl_backups = Label("", CREAM, 10.5)
        self.lbl_backups.setWordWrap(True)
        cl.addWidget(self.lbl_backups)
        cl.addWidget(Label(self.tr("Open a folder:", "Abrir una carpeta:"), MUTED, 9.5))
        btns = QHBoxLayout()
        btns.setSpacing(8)
        btns.addWidget(Button(self.tr("Saves", "Partidas"), "default", lambda: self.open_folder_or_tell(self.save_dirs(self.store.values)[0]), size=10))
        btns.addWidget(Button(self.tr("Cards and quests", "Tarjetas y misiones"), "default",
                              lambda: self.open_folder_or_tell(self.save_dirs(self.store.values)[1]), size=10))
        btns.addWidget(Button(self.tr("Backups", "Copias"), "default", self.on_open_backups, size=10))
        btns.addStretch(1)
        cl.addLayout(btns)
        later = Label(self.tr("To back up now, restore, delete or import saves, use the in-game menu for now: F1 → Saves.",
                              "Para copiar ahora, restaurar, borrar o importar partidas, usa por ahora el menú del juego: F1 → Partidas."), MUTED, 9.5)
        later.setWordWrap(True)
        cl.addWidget(later)
        return self._page([card], self._cards("saves", "Backups"))

    def on_open_backups(self):
        self.open_folder_or_tell(self.backups_dir(self.store.values),
                                 self.tr("There are no backups yet. The folder appears with the first one:",
                                         "Todavía no hay copias. La carpeta aparece con la primera:"))

    # ---- page: mods --------------------------------------------------------------------------------------------------------
    def setup_tab_mods(self):
        top, tl = make_card()
        title = Label(self.tr("INSTALLED MODS", "MODS INSTALADOS"), GOLD_TEXT, 10, bold=True)
        tl.addWidget(with_tip(title, self.tr(
            "A mod is a folder or a .zip with romfs/, romfs_ext/ or exefs/. They load in the order shown (the last one wins) and apply the "
            "next time the game starts. A mod that changes the game's code is installed turned off.",
            "Un mod es una carpeta o un .zip con romfs/, romfs_ext/ o exefs/. Se cargan en el orden de la lista (gana el último) y se aplican "
            "al abrir el juego. Uno que cambie el código del juego se instala apagado.")))
        row = QHBoxLayout()
        row.setSpacing(8)
        row.addWidget(Button(self.tr("Add a .zip", "Añadir .zip"), "gold", self.on_mod_add_zip, height=32, size=10))
        row.addWidget(Button(self.tr("Add a folder", "Añadir carpeta"), "default", self.on_mod_add_folder, height=32, size=10))
        row.addWidget(Button(self.tr("Mods folder", "Carpeta de mods"), "default", self.on_mods_open, height=32, size=10))
        row.addStretch(1)
        tl.addLayout(row)
        self.lbl_mods_msg = Label("", GOLD_TEXT, 10)
        self.lbl_mods_msg.setWordWrap(True)
        self.lbl_mods_msg.setVisible(False)
        tl.addWidget(self.lbl_mods_msg)
        self.mods_lay = QVBoxLayout()
        self.mods_lay.setSpacing(8)
        tl.addLayout(self.mods_lay)
        self.refresh_mods()

        cheats = []
        if self.form is not None:
            card, cl = self.form.section_card("mods", "Cheats")
            warning = Label(self.tr("Cheats change the game's memory: they can break an online hunt or a save. Use them at your own risk.",
                                    "Los trucos cambian la memoria del juego: pueden romper una caza en línea o una partida guardada. "
                                    "Úsalos bajo tu propio riesgo."), WARNING, 10, bold=True)
            warning.setWordWrap(True)
            cl.insertWidget(1, warning)
            cl.addWidget(Button(self.tr("Turn all cheats off", "Apagar todos los trucos"), "default",
                                lambda: self.form.reset_tab("mods"), height=32, size=10), 0, Qt.AlignmentFlag.AlignLeft)
            cheats.append(card)
        return self._page([top], cheats)

    # ---- page: system ------------------------------------------------------------------------------------------------------
    def setup_tab_system(self):
        left = self._cards("system", "Game audio")
        if self.form is not None:
            language, ll = self.form.section_card("system", "Language")
        else:
            language, ll = make_card(self.tr("Language", "Idioma"))
        row = QHBoxLayout()
        label = Label(self.tr("Launcher language", "Idioma del launcher"), CREAM, 10.5)
        row.addWidget(label, 1)
        self.cmb_language = OptionMenu([])
        self.cmb_language.clear()
        for value, text in (("auto", "Auto"), ("es", "Español"), ("en", "English")):
            self.cmb_language.addItem(text, value)
        self.cmb_language.set(self.config.get("ui_language", "auto"))
        self.cmb_language.setFixedWidth(210)
        self.cmb_language.currentIndexChanged.connect(lambda _i: self.on_language_changed(self.cmb_language.get()))
        row.addWidget(self.cmb_language)
        ll.addLayout(row)
        left.append(language)
        left += self._cards("system", "Integration")

        launcher, al = make_card("Launcher")
        for attr, key, default, handler, en, es, tip_en, tip_es in (
            ("sw_animations", "animations", True, self.on_animations_toggled, "Animations", "Animaciones",
             "Soft changes of page and buttons. Off by itself if Windows has animations off.",
             "Suaviza pestañas y botones. Se apagan solas si Windows tiene las animaciones apagadas."),
            ("sw_acrylic", "acrylic", False, self.on_acrylic_toggled, "Acrylic window effect", "Efecto Acrylic",
             "The desktop shows through the window. Windows 11 only. Restart the launcher.",
             "El escritorio se transparenta. Solo Windows 11. Reinicia el launcher."),
            ("sw_auto_updates", "auto_check_updates", True, self.on_auto_updates_toggled, "Check for updates on start",
             "Buscar actualizaciones al abrir", "Tells you about a new version. It installs nothing without asking.",
             "Te avisa si hay versión nueva. No instala nada sin preguntar."),
            ("sw_minimize", "minimize_on_play", True, self.on_minimize_toggled, "Minimize while playing", "Minimizar al jugar",
             "Goes to the taskbar when the game starts and comes back when it closes.",
             "Se va a la barra de tareas al abrir el juego y vuelve al cerrarlo."),
        ):
            switch = Switch(self.tr(en, es), handler)
            if bool(self.config.get(key, default)):
                switch.select()
            setattr(self, attr, switch)
            al.addWidget(with_tip(switch, self.tr(tip_en, tip_es)))

        care, ml = make_card(self.tr("Maintenance", "Mantenimiento"))
        self.btn_setup = Button("", "default", self.on_setup)
        ml.addWidget(self.btn_setup)
        ml.addWidget(Button(self.tr("Open the program folder", "Abrir la carpeta del programa"), "default",
                            lambda: self.open_folder_or_tell(self.base_dir)))
        return self._page(left, [launcher, care], reset="system")

    def refresh_mods(self):
        while self.mods_lay.count():
            item = self.mods_lay.takeAt(0)
            if item.widget():
                item.widget().hide()  # (deleted a moment later: it must not be seen under the new rows meanwhile)
                item.widget().deleteLater()
            elif item.layout():
                self._clear_layout(item.layout())
        user = self.user_dir(self.store.values)
        mods = c4u_mods.list_mods(user)
        if not mods:
            self.mods_lay.addWidget(Label(self.tr("No mods yet. Add a .zip or a folder.", "Aún no hay mods. Añade un .zip o una carpeta."), MUTED, 10.5))
            return
        self.mods_lay.addWidget(Label(self.tr("Load order: the last one wins.", "Orden de carga: gana el último."), MUTED, 9.5))
        for m in mods:
            name = m["name"]
            row = QWidget()
            h = QHBoxLayout(row)
            h.setContentsMargins(0, 0, 0, 0)
            h.setSpacing(8)
            sw = Switch(name, lambda n=name: self.on_mod_toggle(n))
            if m["on"]:
                sw.select()
            # a long name is cut off rather than widening the column (which would put the two columns one under the other)
            sw.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Fixed)
            sw.setMinimumWidth(120)
            set_tip(name, sw)
            h.addWidget(sw, 1)
            tags = []
            if m["romfs"]:
                tags.append("romfs")
            if m["code"]:
                tags.append(self.tr("code (not usable)", "código (no usable)"))
            if tags:
                h.addWidget(Label("  ".join(tags), MUTED, 9.5))
            h.addWidget(Button("▲", "default", lambda n=name: self.on_mod_move(n, -1), width=34, height=28, size=10))
            h.addWidget(Button("▼", "default", lambda n=name: self.on_mod_move(n, 1), width=34, height=28, size=10))
            h.addWidget(Button(self.tr("Remove", "Quitar"), "danger", lambda n=name: self.on_mod_remove(n), width=70, height=28, size=10))
            self.mods_lay.addWidget(row)

    def _clear_layout(self, layout):
        while layout.count():
            it = layout.takeAt(0)
            if it.widget():
                it.widget().deleteLater()

    def _mods_say(self, text):
        self.lbl_mods_msg.setText(text)
        self.lbl_mods_msg.setVisible(bool(text))

    def on_mod_toggle(self, name):
        user = self.user_dir(self.store.values)
        mods = c4u_mods.list_mods(user)
        cur = next((m for m in mods if m["name"] == name), None)
        if cur is None:
            return
        new_on = not cur["on"]
        c4u_mods.set_on(user, name, new_on)
        if new_on and cur["code"]:
            self._mods_say(self.tr(f"{name} changes the game's code: the game turns it off when it starts.",
                                   f"{name} cambia el código del juego: el juego lo apaga al arrancar."))
        else:
            self._mods_say(self.tr("Saved. It applies the next time the game starts.", "Guardado. Se aplica la próxima vez que abras el juego."))

    def on_mod_move(self, name, by):
        c4u_mods.move(self.user_dir(self.store.values), name, by)
        self.refresh_mods()

    def on_mod_remove(self, name):
        if qtshim.messagebox.askyesno("Caravan4URecomp", self.tr(f"Remove the mod {name}? Its folder is deleted.", f"¿Quitar el mod {name}? Se borra su carpeta.")):
            c4u_mods.remove(self.user_dir(self.store.values), name)
            self._mods_say("")
            self.refresh_mods()

    def _mod_result(self, ok, value, code):
        if ok:
            if code:
                self._mods_say(self.tr(f"Installed {value}, turned off: it changes the game's code, which this port cannot use.",
                                       f"Instalado {value}, apagado: cambia el código del juego, que este port no puede usar."))
            else:
                self._mods_say(self.tr(f"Installed {value}. It applies the next time the game starts.", f"Instalado {value}. Se aplica la próxima vez que abras el juego."))
        else:
            reasons = {
                "not_zip": self.tr("A mod is a folder or a .zip.", "Un mod es una carpeta o un .zip."),
                "unzip_failed": self.tr("The .zip could not be unpacked.", "No se pudo descomprimir el .zip."),
                "not_a_mod": self.tr("That is not a mod: it has no romfs, romfs_ext or exefs folder.", "Eso no es un mod: no tiene carpeta romfs, romfs_ext ni exefs."),
                "not_found": self.tr("That path does not exist.", "Esa ruta no existe."),
            }
            self._mods_say(reasons.get(value, str(value)))
        self.refresh_mods()

    def on_mod_add_zip(self):
        path = qtshim.filedialog.askopenfilename(self.tr("Choose a mod (.zip)", "Elige un mod (.zip)"), "", "Mods (*.zip)")
        if path:
            self._mod_result(*c4u_mods.install(self.user_dir(self.store.values), path))

    def on_mod_add_folder(self):
        path = qtshim.filedialog.askdirectory(self.tr("Choose the mod's folder", "Elige la carpeta del mod"), "")
        if path:
            self._mod_result(*c4u_mods.install(self.user_dir(self.store.values), path))

    def on_mods_open(self):
        folder = c4u_mods.mods_dir(self.user_dir(self.store.values))
        os.makedirs(folder, exist_ok=True)
        self.open_folder(folder)

    # ---- status ------------------------------------------------------------------------------------------------------------
    def refresh_status(self):
        self.store.reload()
        if self.form is not None:
            self.form.reload_all()
        state = self.game_state(self.store.values)
        running = self.is_running()
        texts = {
            "missing": self.tr("Caravan4URecomp.exe not found next to the launcher", "No se encuentra Caravan4URecomp.exe junto al launcher"),
            "needs_setup": self.tr("Not prepared yet: the first start asks for your game files", "Sin preparar: la primera vez te pide los archivos de tu juego"),
            "ready": self.tr("Ready to play", "Listo para jugar"),
        }
        self.lbl_state.setText(self.tr("Running...", "En ejecución...") if running else texts[state])
        if state == "ready" or state == "needs_setup":
            play = self.tr("PLAY", "JUGAR") if state == "ready" else self.tr("PREPARE THE GAME AND PLAY", "PREPARAR EL JUEGO Y JUGAR")
        else:
            play = self.tr("Program not found", "Programa no encontrado")
        self.btn_play.configure(text=play, state="normal" if (state != "missing" and not running) else "disabled")
        self.btn_setup.configure(text=self.tr("Prepare the game again (choose files)", "Preparar el juego de nuevo (elegir archivos)"),
                                 state="normal" if state != "missing" else "disabled")
        self._refresh_recompile_card(state, running)
        self.lbl_summary.setText(self.summary())
        self.refresh_saves_label()
        self.refresh_log()

    def summary(self):
        if self.form is None:
            return ""
        shown = self.form.value_text
        resolution = self.store.get("scale")
        resolution = "auto" if resolution == "auto" else f"{resolution}x"
        parts = [
            self.tr(f"Scale {resolution}", f"Escala {resolution}"),
            self.tr("Fullscreen", "Pantalla completa") if self.store.get("fullscreen") == "on" else self.tr("Window", "Ventana"),
            f"FPS: {shown('fps')}",
            f"VSync: {shown('vsync')}",
            self.tr("HD textures", "Texturas HD") + f": {shown('hd_textures')}",
            self.tr("Layout", "Disposición") + f": {shown('mode')}",
        ]
        return "  •  ".join(parts)

    def refresh_saves_label(self):
        if not hasattr(self, "lbl_backups"):
            return
        backups = self.saves_backups(self.store.values)
        if backups:
            import time

            newest = time.strftime("%Y-%m-%d %H:%M", time.localtime(backups[0][1]))
            self.lbl_backups.setText(self.tr(f"Backups: {len(backups)}. The newest: {backups[0][0]} ({newest}).",
                                             f"Copias de seguridad: {len(backups)}. La más reciente: {backups[0][0]} ({newest})."))
        else:
            self.lbl_backups.setText(self.tr("No backups yet: the game makes one when you start it, if there are saves.",
                                             "Aún no hay copias: el juego hace una al abrirlo, si hay partidas."))

    def refresh_log(self):
        if not hasattr(self, "txt_log"):
            return
        text = self.tail_log(40)
        if text != getattr(self, "_log_text", None):
            self._log_text = text
            self.txt_log.setPlainText(text)
            sb = self.txt_log.verticalScrollBar()
            sb.setValue(sb.maximum())

    def _option_changed(self, key):
        self.lbl_summary.setText(self.summary())

    @staticmethod
    def _recover_update():
        """An update that was cut short is undone (c4u_updater.recover_interrupted)."""
        if not c4u_updater:
            return None
        try:
            return c4u_updater.recover_interrupted(c4u_logic.get_base_dir())
        except Exception:
            return {"restored": 0, "problem": "lost"}

    def _tell_recovered(self, result):
        if result["problem"] == "game_open":
            text = self.tr("An update was interrupted before it finished. Close the game and open the launcher again to put it right.",
                           "Una actualización se interrumpió antes de terminar. Cierra el juego y vuelve a abrir el launcher para arreglarlo.")
        elif result["problem"]:
            text = self.tr("An update was interrupted and could not be undone. Download the latest version's zip and unzip it over this "
                           "folder, keeping your Caravan4URecomp.ini and your game folder.",
                           "Una actualización se interrumpió y no se pudo deshacer. Descarga el zip de la última versión y descomprímelo "
                           "encima de esta carpeta, conservando tu Caravan4URecomp.ini y tu carpeta game.")
        else:
            text = self.tr("An update was interrupted before it finished: the files from before it were put back. You can update again.",
                           "Una actualización se interrumpió antes de terminar: se repusieron los archivos de antes. Puedes volver a actualizar.")
        qtshim.messagebox.showinfo("Caravan4URecomp", text)

    def reload_settings(self):
        """Back in the launcher's window: shows what the file says now (the game or an editor may have changed it)."""
        if getattr(self, "form", None) is None or not hasattr(self, "lbl_summary"):
            return
        if self.store.reload():
            self.form.reload_all()
            self.lbl_summary.setText(self.summary())

    def _settings_not_saved(self, error):
        def show():
            qtshim.messagebox.showerror("Caravan4URecomp", self.tr(
                f"The change could not be saved in Caravan4URecomp.ini: {error}",
                f"No se pudo guardar el cambio en Caravan4URecomp.ini: {error}"))
            if self.form is not None:
                self.form.reload_all()  # the controls show what the file really says
        QTimer.singleShot(0, show)

    # ---- actions -----------------------------------------------------------------------------------------------------------
    def on_play(self):
        err = self.launch_game(on_exit=lambda code: self.ui_queue.put(("game_exit", code)))
        if err:
            qtshim.messagebox.showerror("Caravan4URecomp", self.tr(f"The game could not start: {err}", f"No se pudo abrir el juego: {err}"))
            return
        self.refresh_status()
        if self.config.get("minimize_on_play", True):
            QTimer.singleShot(600, self.window.showMinimized)

    def check_library(self):
        """Asks, in the background, whether the code library is the one this version's tools make (c4u_logic.library_status)."""
        def work():
            try:
                self.ui_queue.put(("library_status", self.library_status()))
            except Exception:
                self.ui_queue.put(("library_status", "unknown"))
        threading.Thread(target=work, daemon=True).start()

    def _refresh_recompile_card(self, state, running):
        stale = getattr(self, "_library_state", "unknown") == "stale" and state == "ready"
        self.card_recompile.setVisible(stale)
        if not stale:
            return
        base, update = self.setup_files()
        if base and update:
            text = self.tr(
                "This version changed the game's code library (new hooks), so it has to be made again for this PC. It takes a few minutes and "
                "uses the same game files; your saves are not touched. The game keeps working in the meantime, without the new features.",
                "Esta versión cambió la biblioteca de código del juego (ganchos nuevos), así que hay que hacerla de nuevo para este PC. Tarda unos "
                "minutos y usa los mismos archivos de tu juego; tus partidas no se tocan. Mientras tanto el juego funciona, sin las novedades.")
        else:
            text = self.tr(
                "This version changed the game's code library, so it has to be made again. The files it was made from were not found: use "
                "'Prepare the game again' (System page) and choose them.",
                "Esta versión cambió la biblioteca de código del juego, así que hay que hacerla de nuevo. No se encuentran los archivos con los que "
                "se hizo: usa 'Preparar el juego de nuevo' (pestaña Sistema) y elígelos.")
        self.lbl_recompile.setText(text)
        self.btn_recompile.configure(text=self.tr("Make it again", "Hacerla de nuevo"),
                                     state="normal" if (base and update and not running) else "disabled")

    def on_recompile(self):
        err = self.recompile(on_exit=lambda code: self.ui_queue.put(("game_exit", code)))
        if err == "files":
            qtshim.messagebox.showerror("Caravan4URecomp", self.tr("The game files it was made from were not found: use 'Prepare the game again'.",
                                                                  "No se encuentran los archivos del juego: usa 'Preparar el juego de nuevo'."))
        elif err:
            qtshim.messagebox.showerror("Caravan4URecomp", self.tr(f"It could not start: {err}", f"No se pudo iniciar: {err}"))
        else:
            self.refresh_status()

    def on_setup(self):
        err = self.launch_game(["--setup"], on_exit=lambda code: self.ui_queue.put(("game_exit", code)))
        if err:
            qtshim.messagebox.showerror("Caravan4URecomp", self.tr(f"The game could not start: {err}", f"No se pudo abrir el juego: {err}"))
        else:
            self.refresh_status()

    def open_textures(self):
        path = os.path.join(self.user_dir(self.store.values), "load", "textures")
        try:
            os.makedirs(path, exist_ok=True)
        except OSError:
            pass
        self.open_folder(path)

    # ---- HD textures: PNG pack -> one BC7 file ---------------------------------------------------------------------------------
    def on_convert_textures(self):
        """Converts every texture of the HD pack in <user>\\load\\textures into one block-compressed file (MH4U-BC7.mh4hdpk) that the game
        reads in place of the PNG files: it takes about a third of the video memory and loads faster. All the textures are converted;
        the only choice is a size limit (the originals are not touched)."""
        if getattr(self, "_busy_convert", False):
            return
        if self.is_running():
            qtshim.messagebox.showinfo("Caravan4URecomp", self.tr("Close the game first.", "Cierra el juego primero."))
            return
        exe = self.hdpack_exe()
        folder = os.path.join(self.user_dir(self.store.values), "load", "textures")
        if not exe:
            qtshim.messagebox.showerror("Caravan4URecomp", self.tr("This package has no texture converter (mh4n_hdpack.exe).",
                                                                   "Este paquete no trae el conversor de texturas (mh4n_hdpack.exe)."))
            return
        if not os.path.isdir(folder):
            qtshim.messagebox.showinfo("Caravan4URecomp", self.tr(f"There is no texture pack yet. Put it in:\n{folder}",
                                                                  f"Todavía no hay un pack de texturas. Ponlo en:\n{folder}"))
            return
        if not has_textures_to_convert(folder):
            qtshim.messagebox.showinfo("Caravan4URecomp", self.tr(
                f"There are no PNG textures to convert in:\n{folder}\n\nA converted pack that is already there stays as it is.",
                f"No hay texturas PNG para convertir en:\n{folder}\n\nSi ya tienes un pack convertido ahí, se queda como está."))
            return
        sizes = [(self.tr("No limit: every texture keeps its size", "Sin límite: cada textura conserva su tamaño"), 0),
                 (self.tr("4096 px at most", "4096 px como máximo"), 4096),
                 (self.tr("2048 px at most (about half the disk space)", "2048 px como máximo (la mitad de espacio en disco, aprox.)"), 2048),
                 (self.tr("1024 px at most (the smallest)", "1024 px como máximo (lo más pequeño)"), 1024)]
        names = [name for name, _ in sizes]
        choice, ok = QInputDialog.getItem(self.window, "Caravan4URecomp",
                                          self.tr("Every texture of the pack is converted. Size limit:", "Se convierten todas las texturas del pack. Límite de tamaño:"),
                                          names, 0, False)
        if not ok:
            return
        limit = dict(sizes)[choice]
        text = self.tr("The conversion makes one new file in the textures folder (it can take as much disk space as the PNG pack, or more with no limit) "
                       "and keeps working in the background; your PNG files are not changed or deleted. A converted pack that is already there "
                       "is replaced only if the new one has all its textures. Start?",
                       "La conversión crea un archivo nuevo en la carpeta de texturas (puede ocupar tanto como el pack de PNG, o más sin límite) "
                       "y trabaja en segundo plano; tus PNG no se cambian ni se borran. Un pack convertido que ya exista solo se reemplaza "
                       "si el nuevo tiene todas sus texturas. ¿Empezar?")
        if not qtshim.messagebox.askyesno("Caravan4URecomp", text):
            return
        out = os.path.join(folder, "MH4U-BC7.mh4hdpk")
        args = [exe, folder, "-o", out, "--threads", str(max(1, (os.cpu_count() or 4) - 2)), "--quality", "normal"]
        if limit:
            args += ["--max-size", str(limit)]
        self._busy_convert = True
        self.convert_bar.set(0)
        self.convert_bar.setVisible(True)
        self.ui_queue.put(("convert_state", self.tr("Converting textures...", "Convirtiendo texturas...")))

        def work():
            error = ""
            summary = ""
            try:
                flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)  # normal priority: the conversion is the only thing the user is waiting for
                self._convert_process = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                                         creationflags=flags, close_fds=True)
                pattern = re.compile(r"hdpack: (\d+)/(\d+) textures.*?(?:about (\d+) s left)?$")
                for line in self._convert_process.stdout:
                    m = pattern.search(line)
                    if m:
                        done, total = int(m.group(1)), max(1, int(m.group(2)))
                        self.ui_queue.put(("convert_progress", done / total))
                        left = int(m.group(3)) if m.group(3) else 0
                        eta_en = f", about {max(1, round(left / 60))} min left" if left else ""
                        eta_es = f", faltan unos {max(1, round(left / 60))} min" if left else ""
                        self.ui_queue.put(("convert_state", self.tr(f"Converting textures... {done}/{total} ({100 * done // total}%){eta_en}",
                                                                   f"Convirtiendo texturas... {done}/{total} ({100 * done // total}%){eta_es}")))
                    elif "done:" in line:
                        summary = line.strip()
                    elif line.strip():
                        error = line.strip()
                code = self._convert_process.wait()
                if code == 0:
                    self.ui_queue.put(("info", ("Caravan4URecomp", self.tr(
                        "Done. The game reads the converted file from now on (open it again if it was running). Your PNG files are still there: delete them "
                        "only when you have checked that everything looks right.\n\n" + summary,
                        "Listo. El juego usa el archivo convertido desde ahora (ábrelo de nuevo si estaba abierto). Tus PNG siguen ahí: bórralos solo cuando hayas "
                        "comprobado que todo se ve bien.\n\n" + summary))))
                elif code == 4:
                    self.ui_queue.put(("info", ("Caravan4URecomp", self.tr("The conversion was interrupted. Start it again to continue where it stopped.",
                                                                           "La conversión se interrumpió. Empiézala de nuevo para seguir donde se quedó."))))
                elif code == 5:  # the converter would have lost textures: it left the pack there as it was
                    self.ui_queue.put(("info", ("Caravan4URecomp", self.tr(
                        "Nothing was replaced: your converted pack has textures that the new one would not have. It stays as it is. To make "
                        "a new one from only the files now in the folder, move MH4U-BC7.mh4hdpk somewhere else first.\n\n" + error,
                        "No se reemplazó nada: tu pack convertido tiene texturas que el nuevo no tendría. Se queda como está. Para crear uno "
                        "nuevo solo con los archivos que hay ahora en la carpeta, primero mueve MH4U-BC7.mh4hdpk a otro sitio.\n\n" + error))))
                else:
                    self.ui_queue.put(("error", ("Caravan4URecomp", self.tr(f"The conversion failed: {error}", f"La conversión falló: {error}"))))
            except Exception as e:
                self.ui_queue.put(("error", ("Caravan4URecomp", str(e))))
            finally:
                self._convert_process = None
                self._busy_convert = False
                self.ui_queue.put(("convert_state", ""))
                self.after(0, lambda: self.convert_bar.setVisible(False))

        threading.Thread(target=work, daemon=True).start()

    def _game_exited(self, code):
        self.refresh_status()
        self.check_library()
        if self.window.isMinimized():
            self.window.showNormal()
            self.window.activateWindow()

    def on_app_close(self):
        proc = getattr(self, "_convert_process", None)
        if proc is not None:  # the converter keeps what it did: starting it again continues
            try:
                proc.terminate()
            except OSError:
                pass
        self.poll.stop()
        self.log_timer.stop()

    # ---- updates -----------------------------------------------------------------------------------------------------------
    def on_update_button(self):
        if self.update_info is not None:
            self.install_update()
        else:
            self.check_for_updates(False)

    def check_for_updates(self, silent=False):
        if not c4u_updater:
            if not silent:
                qtshim.messagebox.showinfo("Caravan4URecomp", self.tr("This build has no updater.", "Esta versión no incluye el actualizador."))
            return
        if self._busy_update:
            return
        self._busy_update = True
        self.btn_update.configure(state="disabled")
        self.ui_queue.put(("update_state", self.tr("Looking for updates...", "Buscando actualizaciones...")))

        def work():
            try:
                info = c4u_updater.check(self.version, self.base_dir)
                self.ui_queue.put(("update_available", info))
            except Exception as e:
                text = getattr(e, "message_es" if self.language() == "es" else "message_en", None) or str(e)
                if "404" in str(e) or "404" in text:  # no release with a manifest yet: nothing to update to
                    text = self.tr("No updates published yet.", "Aún no hay actualizaciones publicadas.")
                self.ui_queue.put(("update_state", "" if silent else text))
                self.after(0, lambda: self.btn_update.configure(state="normal"))
            finally:
                self._busy_update = False

        threading.Thread(target=work, daemon=True).start()

    def _show_update(self, info):
        self.btn_update.configure(state="normal")
        if info is None:
            self.update_info = None
            self.btn_update.configure(text=self.tr("Check for updates", "Buscar actualizaciones"))
            self._set_update_status(self.tr("You have the latest version.", "Tienes la última versión."))
            return
        self.update_info = info
        size = getattr(info, "total_bytes", 0) / 1048576
        self.btn_update.configure(text=self.tr(f"Update to {info.version}", f"Actualizar a {info.version}"))
        self._set_update_status(self.tr(f"New version {info.version} ({size:.0f} MB to download).", f"Versión nueva {info.version} ({size:.0f} MB por bajar)."))

    def install_update(self):
        info = self.update_info
        if info is None or self._busy_update:
            return
        if self.is_running() or c4u_updater.running_games(self.base_dir):  # (also one not opened from this launcher)
            qtshim.messagebox.showinfo("Caravan4URecomp", self.tr("Close the game before updating.", "Cierra el juego antes de actualizar."))
            return
        notes = (getattr(info, "notes_es", "") if self.language() == "es" else getattr(info, "notes_en", "")) or ""
        text = self.tr(f"Update to {info.version}?\n\n{notes}\n\nThe launcher closes, applies the changed files and opens again. Your settings and saves are not touched.",
                       f"¿Actualizar a {info.version}?\n\n{notes}\n\nEl launcher se cierra, aplica los archivos que cambiaron y se abre de nuevo. Tus ajustes y partidas no se tocan.")
        if not qtshim.messagebox.askyesno("Caravan4URecomp", text):
            return
        self._busy_update = True
        self.btn_update.configure(state="disabled")
        self.progress.setVisible(True)
        self.ui_queue.put(("update_state", self.tr("Downloading...", "Descargando...")))

        def work():
            try:
                c4u_updater.download(info, self.base_dir, progress=lambda f, rel: self.ui_queue.put(("progress", f)))
                self.ui_queue.put(("update_state", self.tr("Applying... the launcher restarts.", "Aplicando... el launcher se reinicia.")))
                c4u_updater.apply(info, self.base_dir)
                self.after(400, self.qapp.quit)
            except Exception as e:
                msg = getattr(e, "message_es" if self.language() == "es" else "message_en", None) or str(e)
                self.ui_queue.put(("error", ("Caravan4URecomp", msg)))
                self.ui_queue.put(("update_state", ""))
                self.after(0, lambda: (self.btn_update.configure(state="normal"), self.progress.setVisible(False)))
            finally:
                self._busy_update = False

        threading.Thread(target=work, daemon=True).start()


def main():
    qapp = QApplication(sys.argv)
    qapp.setStyle(qtanim.TipStyle())
    qapp.setStyleSheet(STYLE)
    qtanim.install_tips(qapp)
    qapp.setFont(qtshim.font(10.5))
    qtshim.init_threading()
    app = C4ULauncherApp(qapp)
    qtanim.fade_window_in(app.window)
    app.show()
    QTimer.singleShot(0, lambda: qtanim.intro([app.header, app.tabview.bar, app.tabview.stack, app.footer]))
    return qapp.exec()


if __name__ == "__main__":
    sys.exit(main())
