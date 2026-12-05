# FourSwordsRecomp — Pedestal

**Juega a *The Legend of Zelda: Four Swords* en tu PC, de 2 a 4 jugadores en el mismo ordenador — una recompilación nativa del juego de GBA, solo, sin *A Link to the Past*.**

*🇬🇧 Read in English: [README.md](README.md)*

<p align="center">

### ⬇️ [Descargar Pedestal para Windows — v0.0.1-alpha](https://github.com/Jyhsus/FourSwordsRecomp/releases/tag/v0.0.1-alpha)

[`Pedestal-win64.zip`](https://github.com/Jyhsus/FourSwordsRecomp/releases/download/v0.0.1-alpha/Pedestal-win64.zip) · 40,3 MiB · Windows de 64 bits · pre-release

</p>

> ⚠️ **Alfa.** El multijugador local funciona; lo demás está cerrado o planeado (mira la tabla de abajo).
> Necesitas **tu propia ROM** del cartucho USA: no se incluye ni se incluirá.
> El programa no lleva firma de código, así que Windows puede avisarte. No se ha probado en un PC limpio
> sin herramientas de desarrollo, ni con todos los antivirus, ni con varios mandos manejados por una
> persona (mira [PROGRESS.es.md](PROGRESS.es.md)). Espera asperezas.

> **Construido sobre [GBARecomp](https://github.com/mstan/gbarecomp), de Matthew Stan.**
> Este proyecto no existiría sin él: GBARecomp aporta el recompilador ARM7TDMI,
> el hardware de GBA modelado, el launcher, el juego en red por cable Link y el
> runtime que se autocorrige. Si te gusta este proyecto, por favor dale ⭐ y apoya a
> [GBARecomp](https://github.com/mstan/gbarecomp) y sus otros ports, y reporta
> allí los errores del framework.

---

## ¿Qué puedes hacer hoy?

| Modo | Estado | Qué significa en esta alfa |
|---|---|---|
| **Multijugador local** (2–4 jugadores, un PC) | ✅ **Disponible** | Pantalla dividida, una partida por jugador o Invitado, teclado y mandos, menú de pausa con volumen del juego. El teclado es de un solo jugador; los demás necesitan un mando. |
| **Un jugador** (estilo Anniversary) | 📋 Planeado — «Muy pronto» | Dos GBAs virtuales: controlas un Link y el otro te sigue. Cerrado en el launcher. |
| **Netplay** (en línea, 2–4 jugadores) | 🔧 No disponible — «Muy pronto» | El netcode del motor existe pero el juego no se ha probado en línea; cerrado en el launcher. El progreso hecho en línea todavía no se guardaría ([docs/DESIGN.es.md](docs/DESIGN.es.md) §10). |
| **Mods** | 🚧 En desarrollo | La página solo muestra un aviso. |

## Primer arranque, con tu propia ROM (Windows)

1. Descarga [`Pedestal-win64.zip`](https://github.com/Jyhsus/FourSwordsRecomp/releases/download/v0.0.1-alpha/Pedestal-win64.zip)
   (SHA-256 `81958eaab6df0429f1009d15a340cc37cc93213bccdc36648f713517e969900e`) y extrae **todo** en una carpeta vacía donde puedas escribir (no «Archivos de programa»).
2. Abre **`Pedestal.exe`**.
3. Entra en **Multijugador local** y pulsa «Elegir ROM...»: elige tu **ROM estadounidense de *The Legend of Zelda: A Link to the Past & Four Swords*** (código `AZLE`, un `.gba` sin comprimir, SHA-1 `a272055abbbf6c26b0cd54c87395d01699589161`; detalles en [baserom.md](baserom.md)). Tu ROM se lee donde está: no se copia ni se modifica.
4. Pulsa «Preparar el juego». **Solo ocurre una vez:** el juego se crea en tu PC a partir de tu ROM. La primera preparación tardó unos dos minutos en nuestro equipo de pruebas. El tiempo depende de tu PC. Necesita 1 GB libre mientras dura y después ocupa unos 200 MB. Al terminar el juego se abre en «Multijugador local»; las siguientes veces abre al instante.
5. Elige de 2 a 4 jugadores, la partida de cada uno (o «Invitado») y su mando, y pulsa «Empezar».

No hace falta ningún archivo de BIOS de GBA: el programa lleva incorporada una de sustitución con licencia libre. `LEEME-PRIMERO.txt`, dentro del ZIP, explica dónde se guardan tus partidas y cómo copiarlas.

El ZIP **no contiene el juego**: ni ROM, ni BIOS de Nintendo, ni código generado a partir del juego, ni imágenes ni sonido suyos. Sí lleva herramientas libres de MSYS2 (GCC, binutils, MinGW-w64 y bibliotecas) que crean el juego en tu PC; sus licencias están en `licenses/` y el código fuente, en el segundo archivo de la release, [`Pedestal-fuentes-win64.zip`](https://github.com/Jyhsus/FourSwordsRecomp/releases/download/v0.0.1-alpha/Pedestal-fuentes-win64.zip) (327,8 MiB, SHA-256 `e52ede86175a6bb6fb4b99f638796859c2768d5eff6d6c16f8e826260f1ab4b1`; no hace falta para jugar). `SOURCE-OFFER.txt` lo explica.

## Guías y documentos

| Necesitas | Lee |
|---|---|
| Cómo prueba la alfa una persona, paso a paso | [docs/PLAYTEST.es.md](docs/PLAYTEST.es.md) ([English](docs/PLAYTEST.md)) |
| Diseño, objetivos, evidencias y el empaquetado de la alfa | [docs/DESIGN.es.md](docs/DESIGN.es.md) ([English](docs/DESIGN.md)) |
| Hitos, trabajo pendiente y lo no verificado | [PROGRESS.es.md](PROGRESS.es.md) ([English](PROGRESS.md)) |
| La ROM esperada | [baserom.md](baserom.md) |
| Parches locales del motor y su estado en upstream | [patches/README.es.md](patches/README.es.md) ([English](patches/README.md)) |

---

## ¿Qué es esto?

En 2002, *Four Swords* salió en el mismo cartucho de Game Boy Advance que
*A Link to the Past*. Requería de 2 a 4 jugadores, cada uno con su GBA, su
cartucho y un cable Link. En 2011 Nintendo publicó la *Anniversary Edition* para
DSi/3DS, que añadió un modo para un jugador y fases nuevas, pero solo estuvo
disponible gratis por tiempo limitado.

FourSwordsRecomp busca que el juego original de GBA se pueda jugar de forma nativa en PC:

| Objetivo | Cómo | Estado |
|---|---|---|
| **Solo Four Swords** | Arrancar directamente en Four Swords; *A Link to the Past* nunca se inicia | ✅ |
| **Multijugador local, 2–4 jugadores** | Varias GBAs virtuales en un proceso unidas por el cable emulado; pantalla dividida | ✅ alfa |
| **Un jugador, estilo Anniversary** | Dos GBAs virtuales en local; controlas un Link y el otro te sigue; cambias con L/R | 📋 planeado |
| **Multijugador en línea, 2–4 jugadores** | Cada PC ejecuta todas las GBAs virtuales; por la red solo viajan las entradas (netcode con retardo o rollback) | 🔧 framework listo, juego sin probar |
| **Contenido de la Anniversary Edition** | Solo investigación: la versión de DSi es otro código; quizá convertir *datos* de fases desde el dump del propio jugador | 🔬 puede ser imposible |
| **Launcher** | El launcher de GBARecomp, rediseñado: una sola ventana con Inicio, ajustes (oscuro o claro, inglés o español), 4 partidas para crear, renombrar y borrar (las 3 del cartucho, que un jugador también puede jugar, y una 4.ª guardada en `<guardado>.file4.sav` para el multijugador local), controles y la página Local con una tarjeta por jugador. La alfa cierra un jugador, netplay y Mods | ✅ juego local; lo demás, cerrado |
| **Vista 16:9** | Una vista panorámica opcional | 🔬 experimental, con límites conocidos ([docs/DESIGN.es.md](docs/DESIGN.es.md) §11) |

El razonamiento detallado de cada objetivo está en **[docs/DESIGN.es.md](docs/DESIGN.es.md)**.

### Qué significa "recompilación estática"

El código máquina ARM del juego se traduce **por adelantado** a C++ y se compila
como un ejecutable normal. La lógica del juego corre como código nativo en vez de
emularse instrucción por instrucción. El hardware a su alrededor (gráficos,
sonido, temporizadores, chip de guardado, puerto Link) lo modela el runtime de
GBARecomp. Eso permite cosas difíciles para un emulador, como engancharse a las
funciones del propio juego para añadir un modo de un jugador.

## Qué necesitas

* Tu **propio dump** de *The Legend of Zelda: A Link to the Past & Four Swords*
  (**USA**, `AZLE`). SHA-1 y detalles en [baserom.md](baserom.md).

No hace falta ninguna BIOS de GBA: el programa lleva incorporada una de
sustitución con licencia libre,
[Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS) (MIT, DenSinH y
fleroviux; [third_party/cultofgba_bios](third_party/cultofgba_bios/PROVENANCE.md)).
No es la de Nintendo, y sus límites de precisión constan en
[docs/DESIGN.es.md](docs/DESIGN.es.md), sección 8.2.

**No se incluye ni se distribuirá nunca ROM, BIOS de Nintendo, código generado ni recursos del
juego.** El C++ generado deriva de la ROM, así que se produce en tu equipo y está
en `.gitignore`. En la descarga de Windows de la alfa («opción B», Pedestal) el juego no va en el
ZIP: se crea en tu PC, con tu propia ROM, después de que elijas ese archivo (comprobado el 3–4 dic 2026:
ningún byte de la ROM en el ZIP, ni código generado ni ejecutable del juego; [docs/DESIGN.es.md](docs/DESIGN.es.md),
final del documento). El ZIP sí lleva herramientas libres de MSYS2 (GCC, binutils, MinGW-w64 y sus bibliotecas):
sus licencias, los paquetes exactos y dónde obtener el código fuente están en `licenses/` y `SOURCE-OFFER.txt`.
El juego que se crea en tu PC sí contiene código compilado a partir de tu ROM; cómo debe describirse eso es una
pregunta abierta que consta en [PROGRESS.es.md](PROGRESS.es.md) («Distribuir la alfa»).

## Compilar desde el código (Windows)

Solo hace falta si quieres compilar el juego tú mismo en vez de usar la descarga de arriba.

Igual que en la guía de Windows de GBARecomp, el recompilador se compila con
MSVC de Visual Studio y el juego jugable con MinGW-w64 de MSYS2.

Requisitos: Git, Visual Studio 2022 o 2026 (bastan las Build Tools) con
*Desarrollo para el escritorio con C++*, CMake, y [MSYS2](https://www.msys2.org/)
con el toolchain MinGW64 y SDL2:

```sh
# en la consola MSYS2 MINGW64
pacman -S --needed mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-SDL2
```

```powershell
git clone --recurse-submodules https://github.com/Jyhsus/FourSwordsRecomp.git
cd FourSwordsRecomp
# Parches locales del motor, en este orden; CMake se detiene si falta alguno
# (ver patches/README.es.md)
git -C gbarecomp apply ../patches/gbarecomp/0001-runtime-request-quit.patch
git -C gbarecomp apply ../patches/gbarecomp/0002-link-hub-transfer-time-override.patch
git -C gbarecomp apply ../patches/gbarecomp/0003-host-window-gamepad-switch.patch
git -C gbarecomp apply ../patches/gbarecomp/0005-ppu-wide-candidate-init.patch
git -C gbarecomp apply ../patches/gbarecomp/0006-ppu-wide-bg-tile-rows.patch
git -C gbarecomp apply ../patches/gbarecomp/0007-host-window-host-ui.patch
git -C gbarecomp apply ../patches/gbarecomp/0008-runtime-builtin-bios.patch
# Parches locales del launcher
git -C recomp-ui apply ../patches/recomp-ui/0001-launcher-host-ui.patch
git -C recomp-ui apply ../patches/recomp-ui/0002-launcher-gl-init-check.patch

# 1. Compilar el recompilador (MSVC; usa "Visual Studio 17 2022" con VS 2022)
cmake -S gbarecomp -B gbarecomp\build -G "Visual Studio 18 2026" -A x64
cmake --build gbarecomp\build --config Release --target gba_recompile

# 2. Colocar tus archivos (nunca se suben)
mkdir roms
copy "D:\ruta\a\tu\AZLE.gba" roms\zelda_lttp_four_swords_usa.gba

# 3. Recompilar una vez la BIOS de sustitución y generar C++ desde tu ROM (~2 min)
powershell -ExecutionPolicy Bypass -File tools\regen_bios.ps1
powershell -ExecutionPolicy Bypass -File tools\regen.ps1

# 4. Compilar el juego (MinGW64 + SDL2, con ventana y launcher)
$env:PATH = "C:\msys64\mingw64\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target FourSwordsRecomp

# 5. Ejecutar (C:\msys64\mingw64\bin debe estar en el PATH por SDL2.dll y el runtime de C++)
.\build\FourSwordsRecomp.exe
```

Solo para comparaciones, `-DFSR_FREE_BIOS=OFF` compila con tu propia BIOS
original (`gbarecomp\bios\gba_bios.bin`, SHA-1
`300c20df6731a33952ded8c436f7f186d25d3492`), recompilada con
`cd gbarecomp; .\build\Release\gba_recompile.exe --bios bios\gba_bios.bin --config bios\gba_bios.toml`.
Ese paso modifica un archivo de relleno versionado dentro del submódulo
`gbarecomp` (`src/runtime/generated_bios/`). El archivo deriva de tu BIOS: nunca
lo subas ni distribuyas ese ejecutable.

En Linux/macOS aplica los mismos parches y usa `tools/regen_bios.sh`,
`tools/regen.sh` y una compilación normal de CMake. La
[guía de inicio de GBARecomp](https://github.com/mstan/gbarecomp/blob/main/docs/GETTING_STARTED.md)
cubre los problemas de herramientas. La alfa es solo para Windows; no se ha probado una compilación para Linux.

## Hitos

Detalles, trabajo pendiente y lo que no se ha verificado: [PROGRESS.es.md](PROGRESS.es.md).

| Hito | Estado |
|---|---|
| ROM, BIOS y tipo de guardado identificados; `game.toml` escrito | ✅ |
| M1 — el ejecutable nativo pasa por la BIOS y los logos de Nintendo/Capcom hasta la pantalla de selección de archivo | ✅ (Linux sin ventana, 22 oct 2026) |
| M2 — arranque directo en Four Swords: al elegir partida se salta "CHOOSE A GAME" y empieza la intro de Four Swords (`FSR_STOCK_MENU=1` recupera la pantalla original) | ✅ (Windows, 22 oct 2026; el lobby con una GBA aguanta estable 40.000 frames; falta la opción del launcher) |
| M3 — dos consolas enlazadas en local por el cable emulado | ✅ en un proceso; falta el camino de netplay (dos procesos) |
| Multijugador local, 2–4 jugadores | ✅ alfa, publicada como v0.0.1-alpha |
| M4 — un jugador estilo Anniversary | 📋 |
| M5 — en línea 2 jugadores, luego 3–4 | 📋 |
| M6 — investigación del contenido Anniversary (viable / no viable) | 🔬 puede ser imposible |

Cuántas funciones produce la traducción consta con cifras distintas en
[PROGRESS.es.md](PROGRESS.es.md) («Discrepancias conservadas»); las 1.537 que mostraba esta página son una de ellas
y ya no se afirman aquí.

## Estructura del repositorio

| Ruta | Contenido |
|---|---|
| `gbarecomp/` | Framework GBARecomp (submódulo git) |
| `recomp-ui/` | Interfaz del launcher compartida (submódulo git) |
| `game.toml` | Configuración del recompilador y del runtime para `AZLE` |
| `src/` | Código propio: punto de entrada, hooks de Four Swords, las páginas del launcher, el multijugador local |
| `tools/` | `regen.ps1` / `regen.sh` — regenerar C++ desde tu ROM; `package_pedestal.sh` — arma la descarga |
| `packaging/` | Textos que van con la descarga (archivos léeme, oferta de código fuente, página de descarga) |
| `patches/` | Parches locales de GBARecomp y del launcher a la espera de upstream (ver su README) |
| `tests/` | Pruebas del lado del host (`ctest --test-dir build -R "^fs_"`: guardados, distribución de pantallas, ajustes locales, mandos) y guiones de entrada para 2-4 GBAs enlazadas |
| `symbols/` | Nombres de funciones/datos descubiertos con ingeniería inversa |
| `generated/` | C++ generado localmente (ignorado por git) |
| `docs/` | Diseño, hoja de ruta, notas de investigación, la guía de pruebas con personas ([PLAYTEST.es.md](docs/PLAYTEST.es.md)) (inglés y español) |

## Contribuir

Toda ayuda es bienvenida, sobre todo en ingeniería inversa (encontrar la rutina de
selección de juego, las estructuras de los jugadores en RAM, el protocolo Link) y
en pruebas. Los problemas del motor van al
[issue tracker de GBARecomp](https://github.com/mstan/gbarecomp/issues); los
específicos de Four Swords, aquí.

## Créditos

* **[GBARecomp](https://github.com/mstan/gbarecomp)** — Matthew Stan y colaboradores: recompilador, runtime, launcher ([recomp-ui](https://github.com/mstan/recomp-ui)) y netplay.
* **[zeldaret/tmc](https://github.com/zeldaret/tmc)** — decompilación de *The Minish Cap*, referencia para el motor compartido de Capcom/Flagship.
* **[recomp-net](https://github.com/RetroPortingToolKit/recomp-net)** y **[rbengine](https://github.com/RetroPortingToolKit/rbengine)** — red y rollback que usa GBARecomp.
* **[Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS)** — la BIOS de sustitución con licencia libre incorporada al programa.

## Licencia

[PolyForm Noncommercial 1.0.0](LICENSE), la misma licencia que GBARecomp, sobre
el que se construye este proyecto. Solo uso no comercial.

*The Legend of Zelda*, *Four Swords* y *A Link to the Past* son marcas de
Nintendo. Este proyecto no está afiliado ni respaldado por Nintendo ni por los
autores de GBARecomp.
