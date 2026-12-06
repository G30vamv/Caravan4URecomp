
<p align="center"><img src="images/banner-dx12.png" alt="Caravan4URecomp: Monster Hunter 4 Ultimate on Windows" width="100%"></p>

# Caravan4URecomp

**Monster Hunter 4 Ultimate, running natively on Windows with Vulkan or DirectX 12.**

[![Latest release](https://img.shields.io/github/v/release/G30vamv/Caravan4URecomp?filter=windows-v*&label=release)](https://github.com/G30vamv/Caravan4URecomp/releases)
![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-blue)
![Vulkan | DirectX 12](https://img.shields.io/badge/Graphics-Vulkan%20%7C%20DX12-red)
![License](https://img.shields.io/badge/license-GPL--3.0-green)

I built Caravan4URecomp to make it easy to return to the Gathering Hall on PC. Set up your copy once, choose how you want the game to look and play, and head out on your own or with friends.

**[Download for Windows](https://github.com/G30vamv/Caravan4URecomp/releases/latest)** · [Release notes](https://github.com/G30vamv/Caravan4URecomp/releases) · [Leer en español](#español)

**Current release: 0.8.0.** Shader preloading and the launcher preview are part of the upcoming 0.9.0.

Caravan4URecomp is my Windows port of [4u-native](https://github.com/khorne-hub/4u-native) by khorne-hub. It is a **modified
version**: it is not the official 4u-native, and it is not made or endorsed by khorne-hub. All the hard work (the
recompiler, the runtime and the original app) is theirs and CompaLarios18's, and I'm very grateful for it. What I added is
a Windows shell around that runtime, a launcher, and my own code for a large part of what the runtime did with code
derived from Azahar.

> **Legal notice.** This project distributes the port and its source code only. It includes no game code, game assets, ROMs, or keys. Use a legally obtained dump of your own copy of the game.

## Make it your own

- **Graphics.** Choose Vulkan or DirectX 12, scale the internal resolution up to 8×, use HD texture packs, or enable AMD FSR Frame Generation. Shader preloading can reduce interruptions early in play. Widescreen and flexible touch-screen layouts let you play on a single monitor. **Convert HD textures** in the launcher packs PNG textures into a BC7 file and keeps the originals. On GPUs with BC7 support, the pack uses less video memory and can load faster.
- **Launcher and saves.** Pick a graphics profile, remap your controls, manage mods, and import or back up saves. Update directly from the launcher. It downloads only the changed files, so you can skip downloading the ZIP again.
- **F1 menu.** Adjust graphics, bindings and shortcuts in game. Customize the hunting HUD, including individual panels and monster health. See which quests are key and send all quest rewards to the item box in one action.
- **Local Play with friends.** Host or join a room and meet in the Gathering Hall. The port supports Azahar multiplayer rooms. In a hunt where everyone uses the port, a unanimous **ZL + ZR** vote can shorten the post-quest wait. **ZR** or **Tab** can skip the monster defeat cutscene.

## Built-in mods

The built-in hunting aids, shortcuts and cheats below are optional and off by default.

- **Hunt information.** Monster health, part status and size, plus a damage meter.
- **Convenience options.** Hold to gather, show key quests, pause the rewards timer or send rewards to the item box in one action.
- **Cheats.** Damage multiplier, invincibility, infinite items and infinite sharpness. The Mods menu also lets you give yourself items on request.

## A look at the launcher and F1

<p align="center">
  <a href="images/menu-graphics.png"><img src="images/menu-graphics.png" alt="F1 Graphics: Vulkan, internal resolution, frame rate and FSR Frame Generation" width="48%"></a>
  <a href="images/menu-controls.png"><img src="images/menu-controls.png" alt="F1 Controls: keyboard, mouse and controller bindings" width="48%"></a>
</p>

<p align="center"><img src="images/launcher-performance.png" alt="Windows launcher showing the Graphics and Performance options" width="79%"></p>

## Performance while playing online

A sample of the port’s performance during about 49 minutes of online play with Vulkan and **BC7 HD textures enabled on both PCs**.

| Hardware | Settings | Median base FPS |
| --- | --- | ---: |
| Ryzen 5 9600X · GeForce RTX 4070 | 2560 × 1440 output · 6× internal (2544 × 1440) · 165 FPS limit | **165** |
| Radeon RX 6600 | 1920 × 1080 output · 6× internal (2544 × 1440) · 120 FPS limit | **91** |

These are base game FPS, excluding generated frames. Internal resolution refers to the widescreen top screen. Settings and scenes affect performance.

## Get started

1. Use **64-bit Windows 10 or 11** and a GPU with **Vulkan 1.2 or DirectX 12** support.
2. [Download the Windows ZIP](https://github.com/G30vamv/Caravan4URecomp/releases/latest), extract it to a folder you can write to, and open `Caravan4URecomp-Launcher.exe` or **play directly with `Caravan4URecomp.exe`**.
3. On first launch, select your own decrypted **Monster Hunter 4 Ultimate (USA)** base game and **v1.3.0** update. First-time setup builds the game library on your PC.

**Updating.** If your version includes the launcher, close the game and use its updater. You can also extract the new ZIP over your installation. Your saves and settings carry forward. Prepare the game again if prompted.

For building from source, see the [Windows build script](../windows/build.ps1) and the [installation notes](../windows/package/LEEME.txt).

## Credits

- The recompiler and the native runtime: [MH4UltimateDC](https://github.com/CompaLarios18/MH4UltimateDC) by CompaLarios18
  and its contributors.
- 4u-native, the Android app this port is based on: [khorne-hub](https://github.com/khorne-hub/4u-native).
- The single-screen arrangement of the touch screen's menus is based on [Heavenfall Beta](https://github.com/popzol/4u-heavenfall-mod-beta) by popzol and BlitzWOLF (GPL-3.0), taken at commit `7eebb7a`, without its gameplay changes.
- Some of the comforts follow the ideas of [MH4U-QOL-Cheats](https://github.com/jM5557/MH4U-QOL-Cheats) by jM5557 (I wrote them again for this port).
- The libraries used, with their licenses, are listed in `THIRD_PARTY_NOTICES` and `windows/THIRD_PARTY_NOTICES_WINDOWS`.
- The full credits of 4u-native are in its [README](../README.md), which is kept as it was.

## License

Free software under the [GNU General Public License, version 3](../LICENSE) or (at your option) any later version. The code
by khorne-hub carries [additional terms](../ADDITIONAL-TERMS), which still apply: keep the author's credits, mark a changed
version as changed and don't present it as the official one, and give the license and the complete source code with
every copy of the program. New code of this port: Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. The launcher's
Python code is mine, under the GNU Affero General Public License v3, and it bundles PySide6 (LGPL-3.0), Pillow and PyInstaller
(see `windows/THIRD_PARTY_NOTICES_WINDOWS`).

This project is not affiliated with, endorsed by or sponsored by the Great C or the Great N. Monster Hunter is a trademark
of the Great C. The 3DS is a trademark of the Great N. It contains no game code, game data, ROMs or keys. Use it only with
a copy of the game you own.

---

## Español

**Monster Hunter 4 Ultimate, nativo en Windows con Vulkan o DirectX 12.**

Hice Caravan4URecomp para que volver al salón de reunión sea sencillo en PC. Prepara tu copia una vez, ajusta el juego a tu gusto y sal de caza en solitario o con amigos.

**[Descargar para Windows](https://github.com/G30vamv/Caravan4URecomp/releases/latest)** · [Notas de versiones](https://github.com/G30vamv/Caravan4URecomp/releases) · [English](#caravan4urecomp)

**Versión pública actual: 0.8.0.** La precarga de shaders y la vista previa del launcher corresponden a la próxima 0.9.0.

Caravan4URecomp es mi port para Windows de [4u-native](https://github.com/khorne-hub/4u-native), de khorne-hub. Es una
**versión modificada**: no es la oficial ni está hecha ni respaldada por khorne-hub. El trabajo difícil (el recompilador,
el runtime y la app original) es de ellos y de CompaLarios18, y se lo agradezco mucho. Yo añadí un shell para Windows
alrededor de ese runtime, un launcher y código propio para buena parte de lo que el runtime hacía con código derivado de Azahar.

> **Aviso legal.** Este proyecto distribuye únicamente el port y su código fuente. No incluye código, recursos, ROM ni claves del juego. Usa un dump obtenido legalmente de tu propia copia.

### Qué puedes hacer

- **Gráficos.** Elige Vulkan o DirectX 12, sube la resolución interna hasta 8×, usa texturas HD o activa la generación de fotogramas AMD FSR. La precarga de shaders ayuda a reducir interrupciones al empezar. La pantalla ancha y los modos de pantalla táctil te permiten jugar en un solo monitor. **Convertir texturas HD** en el launcher crea un pack BC7 a partir de las texturas PNG y conserva los originales. En GPU compatibles con BC7, el pack ocupa menos memoria de vídeo y puede cargar más rápido.
- **Launcher y partidas.** Elige un perfil gráfico, reasigna botones, gestiona mods e importa o respalda partidas. Actualiza desde el launcher sin descargar de nuevo el ZIP. Solo se descargan los archivos que cambiaron.
- **Menú F1.** Ajusta gráficos, controles y atajos dentro del juego. Personaliza el HUD de caza, sus paneles y la barra de vida del monstruo. Identifica las misiones clave y envía todas las recompensas de la misión al baúl de una vez.
- **Juego local con amigos.** Aloja una sala o únete a ella y reúnete en el salón. El port es compatible con las salas multijugador de Azahar. Si todos juegan con el port, un voto unánime con **ZL + ZR** permite acortar la espera al terminar la misión. **ZR** o **Tab** permite saltar la cinemática al derrotar al monstruo.

### Mods integrados

Las ayudas de caza, las opciones de comodidad y los trucos de esta lista son opcionales y vienen desactivados por defecto.

- **Información de caza.** Vida, estado de las partes y tamaño del monstruo, además del medidor de daño.
- **Comodidad.** Mantener pulsado para recolectar, ver las misiones clave, pausar el tiempo de recompensas o enviarlas al baúl de una vez.
- **Trucos.** Multiplicador de daño, invencibilidad, objetos infinitos y filo infinito. El menú Mods también te permite añadir objetos cuando lo decidas.

### Rendimiento al jugar en línea

Muestra del rendimiento del port durante unos 49 minutos de juego en línea, con Vulkan y **texturas HD BC7 activadas en ambos equipos**.

| Componentes | Ajustes | FPS base, mediana |
| --- | --- | ---: |
| Ryzen 5 9600X · GeForce RTX 4070 | Salida de 2560 × 1440 · Interna 6× (2544 × 1440) · Tope de 165 FPS | **165** |
| Radeon RX 6600 | Salida de 1920 × 1080 · Interna 6× (2544 × 1440) · Tope de 120 FPS | **91** |

Los fotogramas generados quedan fuera del cálculo. La resolución interna corresponde a la pantalla superior en modo panorámico. La escena y los ajustes influyen en el resultado.

### Primer arranque

1. Usa **Windows 10 o 11 de 64 bits** y una GPU compatible con **Vulkan 1.2 o DirectX 12**.
2. [Descarga el ZIP para Windows](https://github.com/G30vamv/Caravan4URecomp/releases/latest), descomprímelo en una carpeta con permiso de escritura y abre `Caravan4URecomp-Launcher.exe` o **juega directamente con `Caravan4URecomp.exe`**.
3. En el primer arranque, selecciona tu propia copia descifrada de **Monster Hunter 4 Ultimate (USA)** y la actualización **v1.3.0**. La preparación genera la biblioteca del juego en tu PC.

**Actualización.** Si tu versión incluye el launcher, cierra el juego y usa su actualizador. También puedes descomprimir el ZIP nuevo sobre la instalación. Conservarás tus partidas y ajustes. Vuelve a preparar el juego si se te pide. Los [créditos](#credits) y la [licencia](#license) están arriba.
