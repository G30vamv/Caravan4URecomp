# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
# Our own code, written from: windows/ingame_menu.h, windows/menu_text.h, windows/win_main.cpp, windows/addr_parse.h and windows/package/LEEME.txt.
"""INI options understood by the Windows game and its launcher."""

from dataclasses import dataclass
import re


@dataclass(frozen=True)
class Option:
    key: str
    tab: str
    section: str
    kind: str
    default: str
    choices: tuple = ()
    min: int | None = None
    max: int | None = None
    step: int | None = None
    unit: str = ""
    restart: bool = False
    in_game: bool = True
    visible: bool = True
    label_en: str = ""
    label_es: str = ""
    help_en: str = ""
    help_es: str = ""
    depends_on: str = ""


TABS: tuple[tuple[str, str, str], ...] = (
    ("graphics", "Graphics", "Gráficos"),
    ("game", "Game", "Juego"),
    ("controls", "Controls", "Controles"),
    ("online", "Online", "En línea"),
    ("saves", "Saves", "Partidas"),
    ("mods", "Mods", "Mods"),
    ("system", "System", "Sistema"),
)

_DEFAULT = ("default", "Default", "Predeterminado")
_AUTO = ("auto", "Auto", "Auto")
_GAME_TOGGLE = (_DEFAULT, ("on", "On", "Sí"), ("off", "Off", "No"))
_INT_MAX = 2_147_483_647

OPTIONS: tuple[Option, ...] = (
    Option("fullscreen", "graphics", "Window", "bool", "off",
           label_en="Fullscreen", label_es="Pantalla completa",
           help_en="Borderless, on the display the window is on. Same as F11 or Alt+Enter.",
           help_es="Sin bordes, en la pantalla donde está la ventana. Igual que F11 o Alt+Enter."),
    Option("width", "graphics", "Window", "int", "1200",
           min=320, max=_INT_MAX, step=1, unit="px", restart=True, in_game=False,
           label_en="Window width", label_es="Ancho de la ventana",
           help_en="Initial width of the window when not in fullscreen.",
           help_es="Ancho inicial de la ventana cuando no está en pantalla completa.", depends_on="fullscreen=off"),
    Option("height", "graphics", "Window", "int", "720",
           min=240, max=_INT_MAX, step=1, unit="px", restart=True, in_game=False,
           label_en="Window height", label_es="Alto de la ventana",
           help_en="Initial height of the window when not in fullscreen.",
           help_es="Alto inicial de la ventana cuando no está en pantalla completa.", depends_on="fullscreen=off"),
    Option("display", "graphics", "Window", "int", "-1",
           min=-1, max=_INT_MAX, step=1, restart=True, in_game=False,
           label_en="Monitor", label_es="Monitor",
           help_en="Where the game opens. Secondary shows up when another display is connected; without it the game opens on the main one.",
           help_es="Dónde se abre el juego. Secundaria aparece si hay otra pantalla conectada; sin ella el juego abre en la principal."),
    Option("vsync", "graphics", "Window", "bool", "on",
           label_en="VSync", label_es="VSync",
           help_en="Shows each frame when the display refreshes. Off can go faster than the display, and the picture may tear.",
           help_es="Muestra cada fotograma al refrescarse la pantalla. Apagado puede superar su frecuencia y cortar la imagen."),
    Option("mode", "graphics", "3DS screens", "choice", "popup",
           choices=(("popup", "Popup", "Recuadro"), ("stacked", "Stacked", "Apiladas"),
                    ("overlay", "Overlay", "Superpuestas"), ("single", "Single", "Una sola"),
                    ("side", "Side", "Lado a lado"), ("large", "Large", "Grande y pequeña")),
           label_en="Layout", label_es="Disposición",
           help_en="Popup: the top screen fills the window and the touch screen shows when needed. The others always show both.",
           help_es="Recuadro: la pantalla de arriba llena la ventana y la táctil sale cuando hace falta. Las demás muestran siempre las dos."),
    Option("touch_show", "graphics", "3DS screens", "choice", "auto",
           choices=(_AUTO, ("always", "Always", "Siempre"), ("hidden", "Hidden", "Oculta")),
           label_en="Touch screen shows", label_es="Pantalla táctil",
           help_en="Auto: when the game needs it. F2 shows or hides it by hand.",
           help_es="Auto: cuando el juego la necesita. F2 la muestra u oculta a mano.",
           depends_on="mode=popup"),
    Option("popup_size", "graphics", "3DS screens", "int", "38",
           min=15, max=80, step=1, unit="%",
           label_en="Popup size", label_es="Tamaño del recuadro",
           help_en="Height of the touch popup, as a share of the window's height.",
           help_es="Altura del recuadro táctil respecto a la altura de la ventana.",
           depends_on="mode=popup"),
    Option("popup_corner", "graphics", "3DS screens", "choice", "bottom-right",
           choices=(("bottom-right", "Bottom-right", "Abajo a la derecha"),
                    ("bottom-left", "Bottom-left", "Abajo a la izquierda"),
                    ("top-right", "Top-right", "Arriba a la derecha"),
                    ("top-left", "Top-left", "Arriba a la izquierda")),
           label_en="Popup corner", label_es="Esquina del recuadro",
           help_en="Corner of the window where the touch popup sits.",
           help_es="Esquina de la ventana donde se pone el recuadro táctil.", depends_on="mode=popup"),
    Option("widescreen", "graphics", "3DS screens", "choice", "off", restart=True,
           choices=(("off", "Default (5:3)", "Predeterminado (5:3)"), ("match", "Match the window", "Igualar la ventana"),
                    *((ratio, ratio, ratio) for ratio in ("16:9", "16:10", "21:9"))),
           label_en="Widescreen", label_es="Pantalla ancha",
           help_en="Draws more of the scene at the sides, without stretching. Match fits your window.",
           help_es="Muestra más escena a los lados, sin estirar. Igualar se ajusta a tu ventana."),
    Option("hide_help", "graphics", "3DS screens", "bool", "off",
           label_en="Hide the help boxes", label_es="Ocultar los cuadros de ayuda",
           help_en="Hides the black one-line help box of the game's menus, which overlaps some of them.",
           help_es="Oculta el cuadro negro de ayuda de una línea en los menús del juego, que tapa algunos."),
    Option("scale", "graphics", "Quality", "choice", "3", unit="x", restart=True,
           choices=(_AUTO, *((str(n), f"{n}x  ({400 * n} × {240 * n})",
                              f"{n}x  ({400 * n} × {240 * n})") for n in range(1, 9))),
           label_en="Internal resolution", label_es="Resolución interna",
           help_en="Sharpness of the 3D scene, HUD and text, as a multiple of 400 x 240. Auto picks the closest to your window.",
           help_es="Nitidez de la escena 3D, el HUD y el texto, en múltiplos de 400 x 240. Auto elige el más cercano a tu ventana."),
    Option("antialiasing", "graphics", "Quality", "bool", "on",
           label_en="Anti-aliasing", label_es="Suavizado de bordes",
           help_en="The game's own edge smoothing. Off is a little lighter; at high resolution edges still look fine.",
           help_es="El suavizado del propio juego. Apagado pesa algo menos; con resolución alta los bordes siguen bien."),
    Option("fov", "graphics", "Quality", "choice", "1.0",
           choices=tuple((v, v, v) for v in ("0.7", "0.8", "0.9", "1.0", "1.1", "1.2", "1.3", "1.4", "1.5")),
           label_en="Field of view", label_es="Campo de visión",
           help_en="Higher shows more around the hunter. 1.0 is the 3DS's.",
           help_es="Más alto muestra más alrededor del cazador. 1.0 es el de la 3DS."),
    Option("hd_textures", "graphics", "Quality", "bool", "on", restart=True, in_game=False,
           label_en="HD textures", label_es="Texturas HD",
           help_en="Loads HD packs (Azahar, Citra or converted .mh4hdpk) from the textures folder.",
           help_es="Carga packs HD (Azahar, Citra o .mh4hdpk convertido) de la carpeta de texturas."),
    Option("hd_texture_max", "graphics", "Quality", "choice", "off", restart=True,
           choices=(("off", "No limit", "Sin límite"), ("4096", "4096 px", "4096 px"), ("2048", "2048 px", "2048 px"),
                    ("1024", "1024 px", "1024 px"), ("512", "512 px", "512 px")),
           label_en="HD size limit", label_es="Límite de tamaño HD",
           help_en="Shrinks larger HD textures: less video memory and faster loading, with less detail.",
           help_es="Reduce las texturas HD mayores: menos memoria de vídeo y carga más rápida, con menos detalle.",
           depends_on="hd_textures=on"),
    Option("fps", "graphics", "Performance", "choice", "default", unit="Hz",
           choices=(_DEFAULT, ("display", "Display", "Tu pantalla"),
                    *((str(n), str(n), str(n)) for n in (30, 60, 120, 180, 240, 300, 360)),
                    ("unlimited", "Unlimited", "Sin límite")),
           label_en="Frame rate limit", label_es="Límite de fotogramas",
           help_en="Default is the game's own. Display matches your monitor. Unlimited uses all the CPU.",
           help_es="Predeterminado es el del juego. Tu pantalla iguala tu monitor. Sin límite usa toda la CPU."),
    Option("fps_counter", "graphics", "Performance", "bool", "off",
           label_en="FPS counter", label_es="Contador de FPS",
           help_en="Frames per second, in the top-left corner.",
           help_es="Fotogramas por segundo, en la esquina superior izquierda."),
    Option("graphics_backend", "graphics", "Performance", "choice", "vulkan", restart=True,
           choices=(("vulkan", "Vulkan", "Vulkan"), ("d3d12", "DirectX 12", "DirectX 12")),
           label_en="Graphics backend", label_es="Motor gráfico",
           help_en="Selects the renderer used on the next start.",
           help_es="Elige el motor gráfico para el próximo arranque."),
    Option("frame_generation", "graphics", "Performance", "bool", "off", restart=True,
           label_en="FSR Frame Generation", label_es="Generación de fotogramas FSR",
           help_en="Adds interpolated frames on supported GPUs. Takes effect when the game starts.",
           help_es="Añade fotogramas intermedios en GPU compatibles. Se aplica al abrir el juego."),
    Option("gpu_thread", "graphics", "Performance", "bool", "off", restart=True, in_game=False,
           label_en="Dedicated GPU thread", label_es="Hilo dedicado para la GPU",
           help_en="Draws on a separate thread. Can raise the frame rate in busy scenes; turn it off if you see glitches.",
           help_es="Dibuja en un hilo aparte. Puede subir los fotogramas en escenas pesadas; apágalo si ves fallos."),
    Option("geometry_cache", "graphics", "Performance", "bool", "on", restart=True, in_game=False,
           label_en="Geometry cache", label_es="Caché de geometría",
           help_en="Reuses unchanged vertex and index data already uploaded to the GPU. Takes effect on the next start.",
           help_es="Reutiliza los vértices e índices ya subidos a la GPU mientras sigan iguales. Se aplica al volver a abrir el juego."),
    Option("shader_fallback", "graphics", "Performance", "bool", "off", restart=True, in_game=False,
           label_en="Fewer shader stutters (experimental)", label_es="Menos parones por shaders (experimental)",
           help_en="Uses a general shader while a new one is prepared. Fewer frozen pictures, with more GPU work. Off if you see glitches.",
           help_es="Usa un shader general mientras prepara el nuevo. Menos imagen pegada, con más trabajo de la GPU. Apágalo si ves fallos."),
    Option("pace", "graphics", "Performance", "choice", "vblank", restart=True, in_game=False, visible=False,
           choices=(("vblank", "VBlank", "VBlank"), ("limiter", "Limiter", "Limitador")),
           label_en="Frame pacing", label_es="Ritmo de fotogramas",
           help_en="Selects VBlank pacing or the game's own frame limiter.",
           help_es="Selecciona el ritmo de VBlank o el limitador de fotogramas del juego."),
    Option("bloom", "graphics", "Effects", "bool", "on",
           label_en="Bloom", label_es="Resplandor (bloom)",
           help_en="Glow over bright areas. Off is sharper and a little faster.",
           help_es="Brillo sobre las zonas claras. Apagado se ve más nítido y va un poco más rápido."),
    Option("motion_blur", "graphics", "Effects", "bool", "on",
           label_en="Motion blur", label_es="Desenfoque de movimiento",
           help_en="Blending with earlier frames that some effects add.",
           help_es="Mezcla con fotogramas anteriores que añaden algunos efectos."),
    Option("depth_of_field", "graphics", "Effects", "bool", "on",
           label_en="Depth of field", label_es="Profundidad de campo",
           help_en="Focus blur of cutscenes (for now they stay sharp with it on). Off is a little faster.",
           help_es="Desenfoque de las cinemáticas (por ahora se ven nítidas con él). Apagado va un poco más rápido."),
    Option("radial_blur", "graphics", "Effects", "bool", "on",
           label_en="Radial blur", label_es="Desenfoque radial",
           help_en="Zoom blur around a roaring monster and in some cutscenes.",
           help_es="Desenfoque de zoom alrededor de un monstruo que ruge y en algunas cinemáticas."),
    Option("haze", "graphics", "Effects", "bool", "on",
           label_en="Heat haze", label_es="Reverberación del calor",
           help_en="Heat shimmer in hot areas.",
           help_es="Ondulación del aire en las zonas calientes."),
    Option("dither", "graphics", "Effects", "bool", "on",
           label_en="Dither", label_es="Dither (tramado)",
           help_en="The 3DS pattern that hides color banding. Above 1x it can look like a fine grid: turn it off.",
           help_es="Tramado de la 3DS que disimula las bandas de color. Con más de 1x puede verse como una rejilla: apágalo."),
    Option("effects", "graphics", "Effects", "choice", "default", choices=_GAME_TOGGLE,
           label_en="Particles", label_es="Partículas",
           help_en="The game's particle effects. Default leaves the game's setting.",
           help_es="Efectos de partículas. Predeterminado deja el ajuste del juego."),
    Option("hud_scale", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="General size", label_es="Tamaño general",
           help_en="Shrinks the hunting HUD toward the corners. It only changes drawing, so it is fine online.",
           help_es="Encoge el HUD de caza hacia las esquinas. Solo cambia el dibujo, así que es seguro en línea."),
    Option("hud_parts", "game", "HUD", "bool", "off",
           label_en="Adjust each part", label_es="Ajustar cada parte",
           help_en="A size of its own for each part of the HUD, on top of the general one.",
           help_es="Un tamaño propio para cada parte del HUD, además del general."),
    Option("hud_scale_clock", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Clock", label_es="Reloj",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("hud_scale_bars", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Health and stamina", label_es="Vida y aguante",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("hud_scale_sharpness", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Sharpness and gauge", label_es="Filo y medidor",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("hud_scale_party", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Party names", label_es="Placas del grupo",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("hud_scale_map", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Area map", label_es="Mapa del área",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("hud_scale_target", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Target camera", label_es="Cámara de objetivo",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("hud_scale_items", "game", "HUD", "int", "100", min=40, max=100, step=5, unit="%",
           label_en="Item bar", label_es="Barra de objetos",
           help_en="This part's own size, on top of the general one. 100% leaves it as it is.",
           help_es="Tamaño propio de esta parte, además del general. 100% la deja igual.",
           depends_on="hud_parts=on"),
    Option("monster_hp", "game", "Hunt information", "bool", "off",
           label_en="Monster life bar", label_es="Barra de vida del monstruo",
           help_en="Life and name of the large monster you hit last. Only reads the game's memory: fine online.",
           help_es="Vida y nombre del último monstruo grande que golpeaste. Solo lee la memoria del juego: seguro en línea."),
    Option("monster_hp_size", "game", "Hunt information", "int", "100", min=50, max=200, step=10, unit="%",
           label_en="Bar size", label_es="Tamaño de la barra",
           help_en="Size of the monster's life plate.",
           help_es="Tamaño de la placa de vida del monstruo.",
           depends_on="monster_hp=on"),
    Option("monster_hp_pos", "game", "Hunt information", "choice", "right",
           choices=(("right", "Top right", "Arriba a la derecha"), ("left", "Top left", "Arriba a la izquierda"), ("middle", "Top middle", "Arriba en el centro")),
           label_en="Bar position", label_es="Posición de la barra",
           help_en="Where the life plate and the damage meter go.",
           help_es="Dónde van la placa de vida y el contador de daño."),
    Option("monster_hp_percent", "game", "Hunt information", "bool", "off",
           label_en="Show percent", label_es="Mostrar porcentaje",
           help_en="Writes the percent of life left on the bar.",
           help_es="Escribe en la barra el porcentaje de vida que queda.",
           depends_on="monster_hp=on"),
    Option("monster_size", "game", "Hunt information", "bool", "off",
           label_en="Size and crown", label_es="Tamaño y corona",
           help_en="Under the bar: the monster's size and the crown it would give. Only reads memory: fine online.",
           help_es="Bajo la barra: el tamaño del monstruo y la corona que daría. Solo lee memoria: seguro en línea.",
           depends_on="monster_hp=on"),
    Option("monster_parts", "game", "Hunt information", "bool", "off",
           label_en="Part breaks", label_es="Roturas de partes",
           help_en="Shows stagger and break progress for each zone. Highlights the last hit.",
           help_es="Muestra el progreso de desequilibrio y rotura de cada zona. Resalta el último golpe.",
           depends_on="monster_hp=on"),
    Option("damage_meter", "game", "Hunt information", "bool", "off",
           label_en="Damage meter", label_es="Contador de daño",
           help_en="Total, per second and last hit. Counts everyone's damage, also online. Only reads memory: fine online.",
           help_es="Total, por segundo y último golpe. Cuenta el daño de todos, también en línea. Solo lee memoria: seguro."),
    Option("qol_hold_gather", "game", "Comforts", "bool", "off",
           label_en="Hold A to gather", label_es="Mantener A para recoger",
           help_en="Keeps carving, gathering, mining or catching while A is held. Only changes controls: fine online.",
           help_es="Sigue despiezando, recogiendo, picando o cazando bichos mientras mantienes A. Seguro en línea."),
    Option("qol_flex_cancel", "game", "Comforts", "bool", "off",
           label_en="Cancel the flex after a drink", label_es="Cancelar la pose al beber",
           help_en="After a potion or ration, any action ends the flex at once. What you drank still works.",
           help_es="Tras una poción o ración, cualquier acción corta la pose al instante. El efecto se mantiene."),
    Option("qol_sharpen_cancel", "game", "Comforts", "bool", "off",
           label_en="Cancel sharpening with B", label_es="Cancelar el afilado con B",
           help_en="Press B while sharpening to roll out of it, as in later games.",
           help_es="Pulsa B mientras afilas para salir con una voltereta, como en juegos posteriores."),
    Option("qol_rewards_no_limit", "game", "Comforts", "bool", "off",
           label_en="No time limit on the rewards", label_es="Sin límite de tiempo en las recompensas",
           help_en="The rewards screen after a quest stops counting down.",
           help_es="La pantalla de recompensas deja de hacer cuenta atrás."),
    Option("rewards_send_all", "game", "Comforts", "bool", "off",
           label_en="Send all the rewards to the box", label_es="Enviar todas las recompensas al baúl",
           help_en="Send to Item Box sends all that fits at once: quest rewards and Felyne comrades' items.",
           help_es="«Enviar al baúl» envía de una vez todo lo que quepa: recompensas y objetos de los camaradas."),
    Option("key_quests", "game", "Comforts", "bool", "off",
           label_en="Mark the key quests", label_es="Marcar las misiones clave",
           help_en="In the village and Gathering Hall boards: ◇ to do, ◆ done.",
           help_es="En los tablones de la aldea y el Gremio: ◇ pendiente, ◆ completada."),
    Option("hid_pads", "controls", "Input devices", "bool", "on", restart=True, in_game=False,
           label_en="HID controllers", label_es="Mandos HID",
           help_en="Reads PlayStation and other controllers directly. Turn it off if one is detected twice.",
           help_es="Lee directamente mandos PlayStation y otros. Apágalo si un mando se detecta dos veces."),
    Option("hidhide_ask", "controls", "Input devices", "bool", "on", restart=True, in_game=False,
           label_en="Ask about HidHide", label_es="Preguntar por HidHide",
           help_en="Asks at start when HidHide stops the game from reading your controller.",
           help_es="Pregunta al abrir si HidHide impide que el juego lea tu mando.", depends_on="hid_pads=on"),
    Option("circle_pad_pro", "controls", "Input devices", "bool", "on", restart=True, in_game=False,
           label_en="Circle Pad Pro", label_es="Circle Pad Pro",
           help_en="The second stick: keep it on to move the camera with the right stick.",
           help_es="El segundo stick: déjalo activo para mover la cámara con el stick derecho."),
    Option("mouse_camera", "controls", "Input devices", "bool", "off", in_game=False,
           label_en="Mouse camera", label_es="Cámara con ratón",
           help_en="Camera with the mouse. Left Alt uses the stylus; F3 switches the mouse mode.",
           help_es="Cámara con el ratón. Alt izquierdo usa el lápiz táctil; F3 cambia de modo."),
    Option("skip_key", "controls", "Shortcuts", "key", "Tab",
           label_en="Skip a cutscene (key)", label_es="Saltar cinemática (tecla)",
           help_en="Click, then press the key. It also keeps its job in the game.",
           help_es="Haz clic y pulsa la tecla. Sigue haciendo también lo suyo en el juego."),
    Option("skip_pad", "controls", "Shortcuts", "padbutton", "",
           label_en="Skip a cutscene (controller)", label_es="Saltar cinemática (mando)",
           help_en="Controller button for Skip. It also keeps its job in the game.",
           help_es="Botón del mando para Omitir. Sigue haciendo también lo suyo en el juego."),
    Option("map_key", "controls", "Shortcuts", "key", "M",
           label_en="Open the map (key)", label_es="Abrir el mapa (tecla)",
           help_en="Opens the world map on the main screen. Only in a village, out of a quest.",
           help_es="Abre el mapa del mundo en la pantalla principal. Solo en una aldea, fuera de misión."),
    Option("map_pad", "controls", "Shortcuts", "padbutton", "b6",
           label_en="Open the map (controller)", label_es="Abrir el mapa (mando)",
           help_en="Controller button for the world map. Only in a village, out of a quest.",
           help_es="Botón del mando para el mapa del mundo. Solo en una aldea, fuera de misión."),
    Option("kick", "controls", "Extra buttons", "choice", "off",
           choices=(("off", "Off", "No"), ("ZL", "ZL", "ZL"), ("ZR", "ZR", "ZR"), ("L", "L", "L"), ("R", "R", "R")),
           label_en="Kick button", label_es="Botón de patada",
           help_en="3DS button for the kick, which otherwise only the touch panel does. ZR is usual.",
           help_es="Botón 3DS para la patada, que si no solo la hace el panel táctil. Lo habitual es ZR."),
    Option("target", "controls", "Extra buttons", "choice", "off",
           choices=(("off", "Off", "No"), ("ZL", "ZL", "ZL"), ("ZR", "ZR", "ZR"), ("L", "L", "L"), ("R", "R", "R")),
           label_en="Target camera button", label_es="Botón de cámara de objetivo",
           help_en="3DS button for the target camera: locks on the monster or cycles through them. ZL is usual.",
           help_es="Botón 3DS para la cámara de objetivo: fija el monstruo o pasa entre ellos. Lo habitual es ZL."),
    Option("skip_end", "controls", "End of quest", "choice", "ZL+ZR",
           choices=(("ZL+ZR", "ZL+ZR", "ZL+ZR"), ("L+R", "L+R", "L+R"), ("L+R+X", "L+R+X", "L+R+X"), ("L+R+Y", "L+R+Y", "L+R+Y"), ("START+L+R", "START+L+R", "START+L+R"), ("off", "Off", "No"),),
           label_en="Buttons to hold", label_es="Botones a mantener",
           help_en="Held together, they end the carving time early. Online, everyone with the port must hold them.",
           help_es="Mantenidos juntos terminan antes el tiempo de despiece. En línea deben hacerlo todos los que usan el port."),
    Option("skip_end_hold", "controls", "End of quest", "choice", "1.0", unit=" s",
           choices=(("0.5", "0.5 s", "0.5 s"), ("1.0", "1.0 s", "1.0 s"), ("1.5", "1.5 s", "1.5 s"), ("2.0", "2.0 s", "2.0 s"), ("3.0", "3.0 s", "3.0 s"), ("4.0", "4.0 s", "4.0 s"), ("5.0", "5.0 s", "5.0 s"),),
           label_en="Hold time", label_es="Tiempo de pulsación",
           help_en="How long to hold them, so a quest is not ended by accident.",
           help_es="Cuánto mantenerlos, para no terminar la misión sin querer.",
           depends_on="skip_end!=off"),
    Option("nick", "online", "Profile and hosting", "text", "",
           label_en="Nickname", label_es="Apodo",
           help_en="Your name in rooms: 4 to 20 letters, digits, spaces, dots, underscores or dashes.",
           help_es="Tu nombre en las salas: de 4 a 20 letras, números, espacios, puntos o guiones."),
    Option("host_port", "online", "Profile and hosting", "int", "24872", min=1, max=65535, step=1,
           label_en="Host port (UDP)", label_es="Puerto para alojar (UDP)",
           help_en="UDP port of your room. Open it on your router so others can join.",
           help_es="Puerto UDP de tu sala. Ábrelo en tu router para que otros puedan entrar."),
    Option("join_address", "online", "Connection", "text", "",
           label_en="Room address", label_es="Dirección de la sala",
           help_en="Host and port of a room, like 203.0.113.7:24872.",
           help_es="Dirección y puerto de una sala, como 203.0.113.7:24872."),
    Option("online_touch", "online", "Connection", "bool", "on", in_game=False,
           label_en="Touch popup in rooms", label_es="Recuadro táctil en salas",
           help_en="Keeps the touch screen visible in town while you are in a room.",
           help_es="Mantiene visible la pantalla táctil en el pueblo mientras estás en una sala.",
           depends_on="touch_show=auto,mode=popup"),
    Option("lobby", "online", "Advanced", "text", "http://88.198.47.46:5000", in_game=False,
           label_en="Public lobby URL", label_es="URL del lobby público",
           help_en="Address of the public room list. Change it only if you know another one.",
           help_es="Dirección de la lista de salas públicas. Cámbiala solo si conoces otra."),
    Option("auto_backup", "saves", "Backups", "bool", "on", restart=True,
           label_en="Back up automatically at start", label_es="Copia automática al abrir el juego",
           help_en="At start, if saves changed. Keeps the 5 newest automatic ones; yours are never deleted.",
           help_es="Al abrir, si cambiaron. Conserva las 5 automáticas más nuevas; las tuyas nunca se borran."),
    Option("damage_mult", "mods", "Cheats", "choice", "1",
           choices=(("1", "1x (off)", "1x (apagado)"), ("1.5", "1.5x", "1.5x"), ("2", "2x", "2x"), ("3", "3x", "3x"), ("5", "5x", "5x"), ("10", "10x", "10x")),
           label_en="Damage multiplier", label_es="Multiplicador de daño",
           help_en="Multiplies the damage of your own hits on large monsters. Other hunters' hits are not changed.",
           help_es="Multiplica el daño de tus golpes a los monstruos grandes. Los de otros cazadores no cambian."),
    Option("invincible", "mods", "Cheats", "bool", "off",
           label_en="Invincible", label_es="Invencible",
           help_en="Your hunter takes no damage.",
           help_es="Tu cazador no recibe daño."),
    Option("inf_items", "mods", "Cheats", "bool", "off",
           label_en="Infinite items", label_es="Objetos infinitos",
           help_en="What you use one at a time in a hunt is not spent. Combining, moving or selling counts as usual.",
           help_es="Lo que usas de uno en uno en una caza no se gasta. Combinar, mover o vender cuenta como siempre."),
    Option("inf_sharpness", "mods", "Cheats", "bool", "off",
           label_en="Infinite sharpness", label_es="Filo infinito",
           help_en="Your weapon does not lose sharpness. Sharpening works as usual.",
           help_es="Tu arma no pierde filo. Afilar funciona como siempre."),
    Option("volume", "system", "Game audio", "int", "50", min=0, max=100, step=5, unit="%",
           label_en="Volume", label_es="Volumen",
           help_en="The volume of the game.", help_es="El volumen del juego."),
    Option("language", "system", "Language", "choice", "auto",
           choices=(_AUTO, ("en", "English", "English"), ("es", "Español", "Español")),
           label_en="In-game language", label_es="Idioma del juego",
           help_en="Language of the F1 menu and of the monster names. Auto follows Windows.",
           help_es="Idioma del menú F1 y de los nombres de monstruo. Auto sigue el de Windows."),
    Option("gpu", "system", "Graphics card", "text", "", restart=True, in_game=False,
           label_en="Card the game uses", label_es="Tarjeta que usa el juego",
           help_en="Automatic takes the dedicated card when there is one. If the chosen card is gone, the game uses the automatic one.",
           help_es="Automática usa la tarjeta dedicada si la hay. Si la elegida ya no está, el juego usa la automática."),
    Option("discord_presence", "system", "Integration", "bool", "on", restart=True, in_game=False,
           label_en="Discord Rich Presence", label_es="Presencia enriquecida de Discord",
           help_en="Shows on Discord that you are playing, and for how long.",
           help_es="Muestra en Discord que estás jugando y por cuánto tiempo."),
    Option("trace_panels", "system", "Diagnostics", "bool", "off", restart=True, in_game=False, visible=False,
           label_en="Trace panels", label_es="Registrar paneles",
           help_en="Enables touch panel tracing.", help_es="Activa el registro de los paneles táctiles."),
    Option("options", "system", "Game files", "text", "", restart=True, in_game=False, visible=False,
           label_en="Runner options", label_es="Opciones de ejecución",
           help_en="Extra command-line arguments for the runner.",
           help_es="Argumentos adicionales de línea de comandos para el ejecutor."),
    Option("game", "system", "Game files", "path", "", restart=True, in_game=False, visible=False,
           label_en="Game folder", label_es="Carpeta del juego",
           help_en="Folder containing the prepared game.", help_es="Carpeta que contiene el juego preparado."),
    Option("code", "system", "Game files", "path", "", restart=True, in_game=False, visible=False,
           label_en="Code library", label_es="Librería de código",
           help_en="Path to the game's recompiled library.", help_es="Ruta a la librería recompilada del juego."),
    Option("user", "system", "Game files", "path", "", restart=True, in_game=False, visible=False,
           label_en="User folder", label_es="Carpeta de usuario",
           help_en="User folder for saves and other game data.",
           help_es="Carpeta de usuario para guardados y otros datos del juego."),
)

_BY_KEY = {option.key: option for option in OPTIONS}

# The graphics profiles: they only set how much is drawn and how, never the window or the layout. "balanced" is the defaults.
# (Starting points, not measured on a range of PCs.)
PROFILE_KEYS = ("scale", "antialiasing", "fov", "bloom", "motion_blur", "depth_of_field", "radial_blur", "haze", "dither",
                "hd_textures", "gpu_thread")
_BALANCED = {key: _BY_KEY[key].default for key in PROFILE_KEYS if key != "fov"}
PROFILES: dict[str, dict[str, str]] = {
    "performance": {**_BALANCED, "scale": "2", "antialiasing": "off", "bloom": "off", "motion_blur": "off", "depth_of_field": "off",
                    "hd_textures": "off", "gpu_thread": "on"},
    "balanced": dict(_BALANCED),
    "quality": {**_BALANCED, "scale": "4"},
}


def profile_of(get) -> str:
    """The profile the values match (`get(key)` -> value), or "custom"."""
    for name, values in PROFILES.items():
        if all(get(key) == value for key, value in values.items()):
            return name
    return "custom"

# The mapper builds these names at runtime. They belong to the F1 button mapper.
INTERNAL_KEYS = frozenset(
    f"{device}_{button}"
    for device in ("key", "pad")
    for button in ("a", "b", "x", "y", "l", "r", "zl", "zr", "start", "select",
                   "up", "down", "left", "right")
)


def by_key(key) -> Option:
    return _BY_KEY[key]


def by_tab(tab) -> list[Option]:
    return [option for option in OPTIONS if option.tab == tab]


def _integer(value: str) -> int | None:
    if not re.fullmatch(r"[+-]?[0-9]+", value):
        return None
    digits = value.lstrip("+-").lstrip("0") or "0"
    if len(digits) > 10:
        return None
    return int(("-" if value.startswith("-") else "") + digits)


def validate(key, value) -> tuple[bool, str]:
    """Validate a launcher edit. Reading the INI leaves stored values intact."""
    option = _BY_KEY.get(key)
    if option is None:
        return False, f"Unknown option: {key}"
    if type(value) is bool and option.kind == "bool":
        return True, "on" if value else "off"
    if type(value) is int:
        try:
            value = str(value)
        except ValueError:
            return False, "The number is too large."
    if not isinstance(value, str) or any(c in value for c in "\r\n\0"):
        return False, "Use a single line of text."
    value = value.strip(" \t")

    if option.kind == "bool":
        setting = value.lower()
        if setting in ("on", "true", "1"):
            return True, "on"
        if setting in ("off", "false", "0"):
            return True, "off"
        return False, "Choose on or off."

    if option.kind == "choice":
        setting = value.lower()
        if key == "scale" and setting in ("9", "10"):
            return True, "8"
        allowed = tuple(choice[0] for choice in option.choices)
        for choice in allowed:  # (some are written in capitals: ZL, ZL+ZR; the choice is given back as the schema spells it)
            if choice.lower() == setting:
                return True, choice
        return False, "Choose one of: " + ", ".join(allowed)

    if option.kind == "int":
        if key == "host_port" and not value:
            return True, option.default
        number = _integer(value)
        if number is not None and option.min <= number <= option.max:
            return True, str(number)
        return False, f"Enter an integer from {option.min} to {option.max}."

    if option.kind == "key":
        # Actual key names are resolved by SDL in the game.
        if not value or value.lower() == "tab":
            return True, "Tab"
        if value.lower() in ("f1", "f2", "f3", "f8", "f11", "escape", "esc"):  # the keys the program itself uses while the game runs
            return False, "That key is used by the program (F1 menu, F2 touch popup, F3 mouse camera, F8 log mark, F11 full screen, Esc)."
        return True, "none" if value.lower() == "none" else value

    if option.kind == "padbutton":
        value = value.lower()
        if value in ("", "none"):
            return True, ""
        bind = re.fullmatch(r"b(?P<button>[0-9]+)|a(?P<axis>[0-9]+)(?P<direction>[+-])", value)
        if bind:
            index = _integer(bind["button"] or bind["axis"])
            if index is not None and index <= _INT_MAX:
                return True, f"{value[0]}{index}{bind['direction'] or ''}"
        return False, "Use bN for a button or aN+ / aN- for an axis."

    if key == "nick" and value and not re.fullmatch(r"[A-Za-z0-9 ._-]{4,20}", value):
        return False, "Use 4 to 20 letters, digits, spaces, dots, underscores or dashes."

    if key == "join_address" and value:
        address = re.split(r"[ \t]", value, maxsplit=1)[0]
        host, separator, port = address.partition(":")
        if len(address) > 255 or not re.fullmatch(r"[A-Za-z0-9.-]+", host):
            return False, "Enter a host name or an IPv4 address, optionally followed by :PORT."
        if separator:
            if not re.fullmatch(r"[0-9]{1,5}", port) or not 1 <= int(port) <= 65535:
                return False, "Enter a port from 1 to 65535."
            return True, f"{host}:{int(port)}"
        return True, host

    return True, value
