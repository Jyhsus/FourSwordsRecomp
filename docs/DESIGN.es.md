# FourSwordsRecomp — Diseño y hoja de ruta

*English version: [DESIGN.md](DESIGN.md)*

Este documento explica **cómo** se piensa resolver cada objetivo del proyecto,
qué aporta ya [GBARecomp](https://github.com/mstan/gbarecomp) y qué falta
construir. Estados: ✅ hecho · 🔧 en curso · 📋 planeado · 🔬 investigación (puede resultar imposible).

---

## 0. Reglas básicas

* **Ningún dato de Nintendo en este repositorio.** Ni ROM, ni BIOS, ni código
  generado (deriva de la ROM), ni dump de DSi, ni recursos extraídos, ni carátulas.
  Cada jugador aporta sus propios dumps y el launcher los verifica por hash.
* **La imagen del cartucho nunca se modifica.** "Quitar" A Link to the Past
  significa *no arrancarlo nunca*, no recortarlo de la ROM (ambos juegos comparten
  un mismo binario y motor; recortarlo solo rompería cosas).
* **El código generado nunca se edita a mano.** Las correcciones van en
  `game.toml`, en los archivos de símbolos o en hooks propios en `src/`, y luego se regenera.

## 1. La base: recompilación estática con GBARecomp ✅/🔧

| Paso | Estado |
|---|---|
| ROM identificada: USA *A Link to the Past & Four Swords*, código `AZLE`, SHA-1 `a272055a…9161` | ✅ |
| BIOS verificada (SHA-1 `300c20df…3492`, la que espera GBARecomp) | ✅ |
| Tipo de guardado: EEPROM de 64 Kbit (`EEPROM_V122` en `0x08427298`) | ✅ |
| `game.toml` escrito. El código está en `0x08000000–0x0813FFFF`; el resto son datos. El análisis previo de tablas de punteros está desactivado por ahora: sobre esta ROM necesita más de 6 GB de RAM | ✅ |
| Generar la ROM completa y compilarla en un ejecutable nativo | ✅ |
| Arranque en frío → BIOS → logos de Nintendo/Capcom → selección de archivo (frame ~900) | ✅ |
| Cobertura estática de todo Four Swords (sin recurrir al intérprete) | 📋 |

GBARecomp traduce el código ARM7TDMI a C++ y lo enlaza con una GBA modelada
(PPU, audio, DMA, temporizadores, EEPROM, puerto serie). El código que el
analizador no encuentra se interpreta la primera vez y se guarda compilado, así
que el juego es jugable mientras se completa la cobertura.

Referencia útil: *The Minish Cap* lo hizo el mismo estudio (Capcom / Flagship)
justo después de Four Swords y comparte mucho del diseño del motor. La
decompilación [zeldaret/tmc](https://github.com/zeldaret/tmc) y
[MinishCapRecomp](https://github.com/mstan/MinishCapRecomp) son las referencias
más cercanas para nombrar funciones y estructuras. Solo se importan *nombres y
direcciones*, nunca código decompilado.

## 2. Arrancar directamente en Four Swords ✅ (falta la opción del launcher)

En el cartucho, el jugador elige primero un archivo de guardado ("CHOOSE A FILE")
y después entre *A Link to the Past* y *Four Swords*.

**Cómo lo hace el cartucho** (encontrado con el depurador TCP, 22 oct 2026):

| Dirección | Qué es |
|---|---|
| `0x03006D10` (u8) | Modo de juego actual; el bucle principal en `0x0800B1B2` llama cada frame a `game_mode_handlers[modo]` (tabla `0x0842731C`) |
| `0x03005050` (u8) | Subestado del modo actual |
| `0x0800B5EC` | `set_game_mode(r0)`: escribe el modo y pone a cero los subestados |
| modo 8 / 6 / 9 / 13 | Selección de archivo / "CHOOSE A GAME" (`0x0803074C`) / Four Swords / A Link to the Past |
| `0x02016D62` (u8) | Cursor de "CHOOSE A GAME": 0 = LttP, 1 = Four Swords |
| `0x08030E0C` | `start_four_swords`: inicializa Four Swords y llama a `set_game_mode(9)` |

Tras elegir archivo, la selección de archivo llama a `set_game_mode(6)`. En
"CHOOSE A GAME", elegir Four Swords llama a `start_four_swords` si hay más de
una GBA conectada; con una sola muestra antes el aviso "This is a Multi-Pak
multiplayer game", y pulsando A se llega igualmente a la intro de Four Swords.

**Implementación:** `src/fs_boot.cpp` engancha el manejador del modo 6
`0x0803074C` (declarado como `[[mod_function_hook]]` en `game.toml`). En su
primer frame, el manejador se convierte en una llamada de cola a
`start_four_swords`, así que al elegir archivo se va directo a la intro de Four
Swords en todas las GBA virtuales. `FSR_STOCK_MENU=1` desactiva el hook para
ver la pantalla original; falta la opción en el launcher.

La primera versión enganchaba `set_game_mode`. Una revisión antes de fusionar
encontró que se le escapaba una entrada al modo 6: `AgbMain` (`0x0800B084`)
llama a `0x08068108` al arrancar. Si IWRAM contiene una marca de traspaso
(`0x54463453` en `0x03000000` más una cadena de 7 bytes), que deja un reinicio
por software, escribe el modo 6 en línea (`0x0803072C`) sin llamar a
`set_game_mode`. Un arranque en frío nunca tiene la marca. Enganchar el
manejador cubre todas las rutas; la entrada en línea se comprobó escribiendo
modo 6 / subestado 0 por TCP en la selección de archivo, y empezó la intro de
Four Swords.

**Cobertura estática necesaria:** a las tablas de modos solo se llega por
punteros a función, así que se declaran como `[[jump_table]]` en `game.toml`.
Al sembrarlas apareció un problema del recompilador: las tablas de saltos
auto-detectadas sin cota ("BX walked") se medían más allá de su final y
sembraban "funciones" ARM en datos que acababan en el relleno `0xFF` de la ROM
(~490.000 funciones, ~20 GB de RAM). `tools/audit_jump_tables.py` las recorta;
su salida es el overlay `symbols/AZLE_symbols.toml`. Resultado: unas 33.000
funciones (33.465 con todas las semillas del M2), generadas en ~1 min. Conviene corregirlo también upstream.

**¿Es segura la llamada de cola?** `start_four_swords` no lee `r0`–`r3`: su
primera instrucción tras `push {lr}` es `bl 0x0800BED8`, que escribe `r0` y
`r1` antes de leerlos. Así que da igual que el hook entre con lo que deje en
`r0` el bucle principal en vez del número de consolas que deja ahí el camino
original. Estas rutas entran en el modo 6, y el hook las cambia todas:

| Entrada | Contexto | Efecto del hook |
|---|---|---|
| `0x0800F87A` `set_game_mode(6)` | Selección de archivo, tras elegir partida | El buscado: directo a Four Swords |
| `0x0803003E` `set_game_mode(6)` | Subestado del modo 5 (tabla `0x084278DC`), reinicializa y vuelve a "CHOOSE A GAME" | Vuelve a Four Swords en su lugar (correcto en una build solo de Four Swords) |
| `0x080310A6` `set_game_mode(6)` | Subestado del aviso Multi-Pak (tabla `0x08427980`), justo tras su propia llamada a `start_four_swords` | Inalcanzable con el hook activo: los subestados del modo 6 nunca se ejecutan |
| `0x0803072C` escritura en línea | `AgbMain` tras un reinicio por software con la marca de traspaso en IWRAM | Directo a Four Swords |

**Lobby alcanzado y estable** (22 oct 2026, Windows, sin ventana). Las
entradas se reprodujeron con `GBARECOMP_INPUT_REPLAY` (crear partida, elegirla,
pulsar A cada 40 frames hasta el frame 20000) y luego el juego quedó en reposo
hasta el frame 40000. Tras la intro completa (Zelda, Vaati, los cuatro Links)
llega al título de Four Swords con "Linking with other systems… Please wait a
moment." en el modo 9, subestado 2, y se queda ahí: sin aborts, con la pila de
retornos a profundidad 0 en los frames 3000, 8000, 20000 y 40000, y pulsar
A/B/START en el lobby no cambia nada.

**El aviso "evicted 511 host-less call-return entries"** era una fuga real
que acababa en `generated call-return stack overflow` (abort) durante la intro.
El runtime apila una dirección de retorno en cada `BL` y la saca al volver.
Los savestates mostraban la pila llenándose de `0x08134A66` y `0x08134A7A`,
las direcciones de retorno de dos trampolines de m4a que llaman a
`*(0x02031AB8)` / `*(0x02031ABC)`. Son las entradas 34/35 (contando desde 0)
de la tabla de saltos del driver de sonido m4a, cuya copia en RAM empieza en
`0x02031A30`, así que el buscador nunca vio los destinos. Todo el driver se ejecutaba en el puente de self-heal,
mezclado con trampolines nativos, y esos retornos nunca se sacaban. El PC del
aviso (`0x08009476`, luego `0x08034FE8`) solo es la llamada que se estaba
apilando cuando la pila se llenó. Esa misma mezcla hacía abortar el puente con
la rutina ARM de IWRAM `0x03005AE0` (copiada desde `0x080008A8`) en cuanto
sonaban efectos. La fuga es anterior al hook: los savestates de la build
original ya tenían 80 entradas.

Arreglo en `game.toml`: la tabla de saltos de m4a (`0x083C2654`, 36
entradas), la tabla de manejadores de IRQ (`0x08427360`, 12 entradas, copiada
por DMA a `0x03000B70` en `0x0800B6D0`; la de VBlank, justo antes, apunta a
código en EWRAM y se deja fuera), `m4aSoundMain` (`0x081346FC`), `SoundMain`
(`0x081339D4`), `MPlayMain` (`0x08134074`), `0x0800B7FC`, un `[[code_copy]]`
más `[[extra_func]]` para `0x03005AE0`, y el grupo de callbacks de
`0x0842757C` (3 entradas). Después de eso ya no se interpreta ninguna
dirección de la ROM en la ruta de Four Swords (comprobado con un registro de
misses limpio durante la ejecución de 40000 frames). La ruta original de A Link
to the Past sigue interpretando muchas funciones de la ROM; ese juego queda
fuera del alcance.

**Nota sobre pruebas:** avanzar frame a frame por TCP (`run_frames`) destapaba
antes estos problemas del puente que la ejecución libre, porque cada paso
termina en un PC arbitrario. Para ejecuciones largas es mejor `--frames N` con
`GBARECOMP_INPUT_REPLAY` (líneas `frame,0xKEYINPUT`) y `--dump-png` /
`--dump-state`.

**Resuelto en el M3 (sección 9):** el código Thumb en IWRAM
`0x03006D18`–`0x03006E96` es el `SoundMainRAM` del driver de sonido m4a,
declarado ahora como `[[code_copy]]`; el modo de un jugador es totalmente
estático.

## 3. Un jugador como en la Anniversary Edition 📋

**Qué hace la Anniversary Edition de DSi:** dos Links en lugar de cuatro, sobre
los mapas de dos jugadores. El segundo Link sigue al líder; L/R cambia qué Link
controlas (el otro se sienta y se puede levantar); un silbato (X) llama al otro
Link y devuelve el control al verde. Los puzles de bloques que requieren varios
Links se resuelven con ayuda automática.

**Por qué el juego de GBA no puede hacerlo solo:** cada jugador de Four Swords es
una GBA distinta con su propia copia del juego, sincronizadas por el cable Link.
El juego no deja empezar una aventura con una sola consola.

**Plan — un "grupo virtual" local:**

1. Iniciar una sesión *local* con **dos GBAs virtuales unidas por el cable
   emulado**, en el mismo proceso. GBARecomp ya ejecuta varias `GbaInstance`
   sobre una línea de tiempo común con un hub de cable (`GbaLinkHub`) para el
   juego en red; el modo de un jugador reutiliza eso sin red.
2. Mostrar solo la pantalla del Link que controlas.
3. Un **enrutador de entradas** decide qué recibe cada GBA virtual en cada frame:
   * el Link controlado recibe tu mando;
   * el otro recibe un *controlador de seguimiento*: entradas calculadas a partir
     de las posiciones de ambos Links leídas de la RAM (caminar hacia el líder,
     detenerse al estar cerca).
4. **Cambio (L/R):** intercambiar quién recibe el mando real y qué pantalla se ve.
   **Silbato:** llamada/teletransporte del otro Link, hecho guiando al
   seguidor o, si hace falta, con un hook pequeño y propio.
5. Ayuda en puzles (empujar bloques entre dos, Nokkun/Hikkun): detectar la
   situación por el estado del juego y hacer que el seguidor imite el empuje.

Los pasos 1–4 solo necesitan las direcciones en RAM de los objetos de jugador,
trabajo normal de ingeniería inversa. El paso 5 es el más difícil y va al final.

## 4. Multijugador en línea, de 2 a 4 jugadores 🔧

El netplay de GBARecomp ya admite **2–4 puestos**, con sincronización por
retardo o rollback (retardo por defecto con 3–4 jugadores), LAN o Internet
mediante un relé UDP, y puntos de control de sesión. `src/main.cpp` fija
`max_players = 4`.

**Por qué esto no es "un cable Link por Internet":** mandar las transferencias
del cable por la red haría que cada intercambio esperara al ping, y el juego se
trabaría o desincronizaría. En su lugar, **el PC de cada jugador ejecuta todas las
GBAs virtuales** de la partida, unidas por un cable emulado *localmente*. Por la
red solo viajan las entradas de los mandos. Todos los PCs calculan exactamente el
mismo resultado, así que el código multijugador original funciona sin cambios y
la latencia se maneja con retardo de entrada o rollback.

| Paso | Estado |
|---|---|
| Netplay compilado, 4 puestos permitidos | ✅ (código) |
| Verificar el protocolo serie de Four Swords en `GbaLinkHub` (2 consolas, local) | ✅ (sección 9) |
| 3 y 4 consolas, local | ✅ (sección 10) |
| En línea 2 jugadores, luego 3–4 | 📋 |
| Cada GBA virtual arranca directo en Four Swords (sección 2) | ✅ (secciones 9–10) |

Cada jugador necesita su propia ROM y BIOS verificadas, igual que en 2002 cada
jugador necesitaba su propio cartucho.

## 5. Contenido de la Anniversary Edition 🔬

La Anniversary Edition añadió el **Reino de los Recuerdos** (zonas basadas en
*The Legend of Zelda*, *A Link to the Past* y *Link's Awakening*) y la
**Prueba del Héroe** (versiones más difíciles de las fases).

**Estado honesto: puede que no sea posible.** La Anniversary Edition es un
programa DSiWare para las CPUs ARM9/ARM7 de la DS, no código de GBA, así que
GBARecomp no puede recompilarlo y no se puede reutilizar su código. Lo que *quizá*
sí se pueda:

1. Investigar, con el dump de DSi del propio jugador, si las fases nuevas se
   guardan como datos (salas, tilesets, objetos) en un formato parecido al de GBA.
2. Si es así: un conversor que se ejecute **en el equipo del jugador al
   iniciar**, lea su dump de DSi y construya las fases extra como mod (`.gbamod`)
   para el motor de GBA. Nada de la versión de DSi se distribuiría nunca.
3. La Prueba del Héroe son sobre todo versiones más duras de fases existentes;
   parte podría rehacerse con ajustes de datos incluso sin el dump de DSi.

Si la investigación muestra que los formatos no tienen relación, este objetivo
se descarta y se documenta así.

## 6. Launcher 🔧

El launcher es el **recomp-ui** compartido de GBARecomp (Dear ImGui), ya
enlazado en `CMakeLists.txt`:

* pide la **ROM USA** y la **BIOS de GBA**, comprueba el SHA-1 y las recuerda;
* ajustes (vídeo, audio, controles) y pestaña **Netplay** (crear/unirse, 2–4 jugadores);
* el botón **Multiplayer** de la pantalla de partidas: Local (pantalla
  dividida, sección 10) u Online (la pestaña Netplay) ✅; 📋 "Un jugador
  (estilo Anniversary)";
* 🔬 un campo opcional para la **Anniversary Edition de DSi**, solo si la sección 5 resulta viable.

## 7. Hitos

1. **M1 — Arranca:** el ejecutable nativo llega a la pantalla de selección del cartucho.
2. **M2 — Arranque directo en Four Swords** y lobby estable con una consola.
3. **M3 — Sesión local de 2 consolas** por el cable emulado (prueba el protocolo). ✅ en un proceso (sección 9); falta el camino de netplay. Multijugador local en pantalla dividida para 2–4 jugadores: sección 10.
4. **M4 — Un jugador estilo Anniversary** (seguir, cambiar, silbato).
5. **M5 — En línea 2 jugadores**, luego **3–4**.
6. **M6 — Investigación del contenido Anniversary** (viable / no viable).

Entre el M2 y el M3 van los puntos de la sección 8: partidas en 3 ranuras, sin
BIOS para el usuario e interfaz estilo Ship of Harkinian.

## 8. Plan de trabajo después del M2 (por orden de prioridad)

Estos tres puntos van antes del M3, en este orden.

### 8.1 Partidas en 3 ranuras ✅ (falta el parche en upstream)

**Problema:** al salir de Four Swords el juego vuelve al modo 6 ("CHOOSE A
GAME"), y el hook de arranque directo (sección 2, ahora en el manejador del
modo 6, `0x0803074C`) lo devuelve a Four Swords. No hay forma de salir.

**Modelo decidido:** un solo `.sav`. Las 3 ranuras originales del cartucho son
las 3 partidas del launcher. No hay formato de guardado propio, y el `.sav`
sigue sirviendo en cualquier emulador.

Ingeniería inversa necesaria:

1. Estructura de las ranuras en la EEPROM (64 Kbit, 8 KiB): posición y tamaño
   de cada ranura, el nombre, la marca de "ranura en uso" y el checksum
   (algoritmo y rango que cubre).
2. La rutina que carga una ranura en la selección de archivo (modo 8), para
   aplicar la elección del launcher sin mostrar "CHOOSE A FILE".
3. El modo que pide Four Swords al salir, para que "Salir al menú" vuelva al
   launcher en vez de entrar en bucle.
4. El nombre de la partida: longitud máxima y caracteres permitidos (la tabla
   de caracteres del propio juego).

Resultado:

* El launcher muestra las 3 ranuras con su nombre y permite crearlas,
  renombrarlas y borrarlas. El nombre del launcher **es** el nombre de la
  partida dentro del juego.
* Al elegir una ranura el juego entra directo a Four Swords, sin "CHOOSE A FILE".
* "Salir al menú" vuelve al launcher.

**Hallazgos (23 oct 2026):**

*Estructura de la EEPROM.* El `.sav` guarda cada bloque de 8 bytes de la
EEPROM con los bytes invertidos; los offsets de abajo están en el orden del
juego. Una tabla de descriptores en `0x0814C654` (8 entradas de 12 bytes:
tamaño, cabecera A, cabecera B, datos A, datos B) gobierna todos los accesos.
Cada copia se escribe en su offset y otra vez en `+0x1000`; la copia B solo se
usa si falla la escritura de la A.

| Entrada | Tamaño | Cabecera A / B | Datos A / B | Contenido |
|---|---|---|---|---|
| 0–2 | `0x480` | `0x40`, `0x50`, `0x60` | `0x100`, `0x600`, `0xB00` | parte de A Link to the Past de las partidas 1–3 |
| 3 | `0x20` | — | `0x000` | texto de firma del cartucho |
| 4–6 | `0x40` | `0x70/0x80`, `0x90/0xA0`, `0xB0/0xC0` | `0x580/0x5C0`, `0xA80/0xAC0`, `0xF80/0xFC0` | cabeceras de partida de Four Swords |
| 7 | `0x10` | `0x20/0x30` | `0x0E0/0x0F0` | bloque de sistema, se carga en `0x03000000` |

Una cabecera de estado es `u16 suma, u16 -suma, u32 firma`: `S4FT` = válida,
`INIT` = vacía, `DelF` = borrada (estas dos con `0xFFFF 0xFFFF`). El checksum
(`0x080679B0`) suma cada `u16` XOR el número de bytes que quedan, primero
sobre la firma y luego sobre los datos. Cabecera de partida: `+0x04` = `0x11`,
`+0x08` nombre (6 bytes, rellenos con ceros), `+0x24`/`+0x25` = 1 en una
partida nueva, `+0x3F` = 3. Una ranura está en uso si carga y su nombre no
está vacío (`0x080111F8`). Crear una partida deja la parte de A Link to the
Past en `INIT`; borrarla escribe `DelF` en las dos partes y no toca los datos.
Los dos juegos comparten las 3 partidas, así que borrar una también borra su
progreso de A Link to the Past, igual que en el cartucho. Código:
`0x08067940`–`0x080681D0` (EEPROM), `0x080111F8`–`0x08011476` (ranuras; copia
en RAM de las cabeceras en `0x0200B250 + i*0x40`).

*Nombre.* Como máximo 6 caracteres, en Windows-1252: `A–Z a–z 0–9`, espacio,
`' - : ! ? , .`, `À Â Ä Æ Ç È É Ê Ë Ì Î Ï Ð Ñ Ò Ô Ö Œ Ù Û Ü` y sus minúsculas
(sacado tecleando cada casilla de "ENTER A NAME").

*Bloque de sistema (`0x03000000`, entrada 7).* `S4FT`, `[4]` = partida
actual, `[5]`–`[8]` opciones, `[9]` longitud del nombre y `[10..15]` el nombre
que usa Four Swords. Tras un reinicio por software con `GoGameS` en `[9]`,
`AgbMain` (`0x08068108`) se salta la selección de archivo y entra directamente
en el modo 6 (`0x0803072C`). El sub-estado 0 del modo 6 (`0x080308F8`) recarga
la partida `[4]` (`0x08011418`) y copia su nombre al bloque (`0x080681D0`).

*Implementado.* `src/fs_save.{h,cpp}` lee y edita el `.sav` igual que el juego
(probado con `tests/fs_save_test.cpp` contra partidas escritas por el juego;
`Image::blank()` coincide byte a byte con un `.sav` de primer arranque y toma
los textos fijos de la ROM del jugador). `--slot 1-3` arranca una partida
directamente: un hook en el reinicio de pantalla `0x0800BED8`, filtrado a la
llamada de AgbMain, pone `[4]` y los mismos bytes de modo que `0x0803072C`. El
hook del modo 6 ahora deja correr el sub-estado 0 antes de iniciar Four
Swords; hasta ahora, si se saltaba la selección de archivo, Four Swords
arrancaba con el nombre por defecto "LINK". Comprobado: `--slot 2` llega a la
intro de Four Swords en el frame 300 (por la selección de archivo tardaba
~900) con el nombre correcto en el bloque de sistema, y al lobby en el frame
20000 con la pila de retornos a 0, tanto con `--slot` como por la selección de
archivo.

*Salida.* Four Swords sale por el sub-estado 7 (`0x08030018`) de la tabla de
`0x084278C0` (usada en `0x0802FB20`; el sub-estado 6 vuelve al modo 9): espera
al fundido, reinicia la pantalla y llama a `set_game_mode(6)` (`0x0803003E`).
El sub-estado 2 del modo 9 (`0x0802FAEC`, tabla `0x08427830`) despacha esos
pasos del lobby según `0x03000BFC`. Con una sola GBA ninguna tecla saca del
lobby, pero escribir 7 en `0x03000BFC` ahí reproduce la salida.

Un hook en `0x08030018` actúa cuando el indicador de fundido `0x03000520` está
a cero. Con `--slot` llama a `gbarecomp::request_quit()`: el bucle se detiene
al final del frame y `run_game()` sale por su camino normal, escribiendo el
`.sav` (se escribe cuando paran las escrituras y al cerrar, así que terminar
el proceso desde un hook podría perder una partida). Sin `--slot` desactiva el
hook de arranque directo, de modo que aparece el "CHOOSE A GAME" original en
vez de un bucle. `request_quit()` es un parche local de GBARecomp
(`patches/gbarecomp/0001-runtime-request-quit.patch`, redactado como el PR
para upstream; ver `patches/README.es.md`). Comprobado desde un savestate del
lobby con el paso 7 forzado: con `--slot` termina con código 0 en ese frame;
sin él el juego muestra "CHOOSE A GAME".

*Pantalla del launcher (23 oct 2026).* Tras el **Play** del launcher
recomp-ui, `src/fs_slots_ui.cpp` abre una pantalla de partidas: las 3
partidas con su nombre, y **New file**, **Rename**, **Erase** (avisando de que
también se borra el progreso de A Link to the Past de esa partida) y **Play**;
**Back** o Esc vuelve al launcher. Es una ventana pequeña y propia del juego
(SDL2 + OpenGL + Dear ImGui), compilada en `game_launcher_ui` con el ImGui de
recomp-ui y pintada con el tema GBA y las fuentes del launcher, así que
recomp-ui no necesita cambios. El nombre se escribe o se elige en una
cuadrícula con los 112 caracteres de "ENTER A NAME"
(`fsr::save::name_characters()`); los caracteres que no están en ella no
llegan al campo y el campo se detiene en 6. Cada cambio pasa por `fs_save` y
se guarda al momento (renombrado atómico). Si aún no hay `.sav`, la primera
partida parte de `Image::blank()`, creado a partir de la ROM que verificó el
launcher. El `.sav` es el que usará `run_game()`: `--save-path`; si no, el
`saves/four_swords_usa.sav` de game.toml junto al `.toml`; si no, el nombre
de la ROM con `.sav`.

`main()` es un bucle: launcher → pantalla de partidas → `run_game()` con esa
partida (el mismo camino que `--slot`). Si la sesión termina porque el
jugador salió de Four Swords (`fsr::quit_to_menu()`), el bucle vuelve a abrir
el launcher (forzado con `--launcher`, para que aparezca aunque esté marcado
"Skip launcher on boot"). Cerrar una ventana sigue cerrando el programa.
`run_game()` admite ser llamado otra vez en el mismo proceso (reinicia sus
hooks de cada sesión al entrar). La pantalla de partidas y el bucle se saltan
en los mismos casos que el launcher (ejecuciones sin ventana o por script,
`--rom` explícito, `--no-launcher`, `GBARECOMP_NO_LAUNCHER=1`) y en las
sesiones de netplay; con `--slot` explícito, salir sigue cerrando el
programa.

Comprobado en Windows con la build con ventana y un `.sav` de prueba nuevo:
crear (letras tecleadas, una "É" de la cuadrícula, una tecla fuera de la
cuadrícula ignorada, el 7.º carácter rechazado), renombrar, borrar, jugar la
partida 2 (intro de Four Swords sin "CHOOSE A FILE"; `0x03000004` = 1 y el
nombre en el bloque de sistema), salir desde el lobby (savestate con el paso 7
forzado) de vuelta al launcher, una segunda vuelta completa en el mismo
proceso, y cerrar el launcher termina el proceso. `fs_save_test` pasa; sin
ventana, `--slot` con la salida sigue terminando con código 0.

**Falta:** enviar el parche de `request_quit()` a upstream; comprobar la
salida real con dos GBAs (M3).

### 8.2 Sin BIOS para el usuario 📋

Ahora el jugador tiene que aportar la BIOS de GBA. GBARecomp ya tiene HLE
opcional de las SWI de cálculo, copia y descompresión
(`src/runtime/bios_hle.cpp`) y un salto del arranque (`bios_hle_boot_skip`),
pero `IntrWait` (`0x04`), `VBlankIntrWait` (`0x05`) y el vector de
interrupciones (`0x18`) siguen ejecutándose en la BIOS recompilada, así que
todavía hay que enlazarla.

Plan:

1. HLE de `IntrWait` (`0x04`) y `VBlankIntrWait` (`0x05`): esperar hasta que
   aparezcan los bits pedidos en `0x03007FF8` y luego borrarlos, como hace la
   BIOS real.
2. HLE del vector de interrupciones: guardar registros, llamar al manejador de
   `0x03007FFC` y volver, sin código de la BIOS.
3. HLE del arranque (el salto que ya existe) y poder iniciar **sin ningún
   archivo de BIOS**.
4. Dos versiones, elegidas al compilar (política de HLE de GBARecomp):
   **desarrollo** con la BIOS real como referencia, y **pública** solo con HLE.
5. Validar frame a frame contra la BIOS real (comparando savestates y
   framebuffer en el arranque y en el lobby de Four Swords).
6. Prepararlo como contribución a GBARecomp: son servicios del motor, no
   código propio del juego.

### 8.3 Interfaz estilo Ship of Harkinian 📋

* Una pantalla propia al abrir: **Jugar / Multijugador / Opciones / Salir**.
* Una barra de menú dentro del juego que se abre con **F1**.
* Se mantiene la lista de salas; el inicio de sesión con Discord sigue siendo opcional.
* Solo arte propio (nada de recursos de Nintendo, ver sección 0).

## 9. M3 — Dos GBAs en un cable ✅ (local, un proceso)

**Resultado (23 oct 2026):** dos GBAs virtuales en un mismo cable
`GbaLinkHub`, en un solo proceso y sin red, arrancan en frío, se enlazan en el
lobby de Four Swords y entran juntas en la misma partida (modo 2). Los botones
de cada GBA mueven a su propio Link y las dos pantallas muestran la misma
escena. La ejecución es determinista (el mismo hash del estado final en cada
ejecución) y totalmente estática: las sesiones enlazadas no tienen intérprete
de respaldo, así que todo lo que alcanzan es nativo.

**Herramienta.** `tools/link_probe.cpp` genera `FourSwordsLinkProbe` (no se
compila por defecto: `ninja -C build FourSwordsLinkProbe`). Ejecuta de 2 a 4
máquinas en un cable con el código generado y los hooks del juego, un `.sav`
por máquina (solo lectura), botones por guion para cada máquina, capturas BMP,
una traza de los bytes de modo y los registros SIO, y un estado final de toda
la sesión desde el que continuar:

```sh
FourSwordsLinkProbe --rom roms/zelda_lttp_four_swords_usa.gba --bios gbarecomp/bios/gba_bios.bin \
  --save0 a.sav --save1 b.sav --slot 2 --frames 2800 --inputs tests/m3_two_gba.inputs \
  --trace 100 --shots 1700,2450,2600,2760 --out m3
```

Con `tests/m3_two_gba.inputs` (A y Start alternos desde el frame 1500, y
después la GBA 1 anda a la derecha y la GBA 2 a la izquierda): intro de Four
Swords en el frame 300, lobby enlazado hacia el 1.700 (cada GBA muestra las
insignias P1 y P2 y "YOU" en la suya), modo 5 hacia el 2.000, las dos en la
partida desde el ~2.100–2.300; los movimientos de los frames 2.500 y 2.650 se
ven en las dos pantallas. 2.800 frames de dos GBAs tardan ~13 s.

**Qué hizo falta:**

1. *El código IWRAM de `0x03006D18–0x03006E96` no es código de link.* Es el
   `SoundMainRAM` del driver de sonido m4a, copiado por la inicialización del
   sonido (CpuSet en `0x08134692`, literales en `0x081346D8`: origen
   `0x08133A58`, `0x400` bytes). Declarado como `[[code_copy]]` con su
   entrada Thumb, su cuerpo ARM (`0x03006D24`) y su cola Thumb
   (`0x03006DA6`); un jugador queda `FULLY_STATIC` (sin fallos de despacho ni
   instrucciones interpretadas).
2. *Otro código en RAM, necesario una vez enlazadas.* EWRAM:
   `0x08000318 → 0x02030950` (`0x40`, ARM, el código de IRQ del cable) y
   `0x0800C7E8 → 0x02030590` (`0x200`, Thumb, el manejador de VBlank),
   copiados desde el pool de `0x0800C4D0`. IWRAM: `0x08008FA4 → 0x03000530`
   (`0x300`), `0x080007C4 → 0x03000E40` (`0x100`) y
   `0x0800023C → 0x03006740` (`0xE0`), todos ARM, desde el pool de AgbMain en
   `0x0800B158`. Cada uno comprobado byte a byte contra la RAM.
3. *Funciones alcanzadas solo por punteros en datos de la ROM* (descriptores
   de objetos y estados, como `0x08427C28 → 0x0803DBD5`).
   `tools/scan_code_pointers.ps1` declara cada palabra alineada de la zona de
   datos (desde `0x08138000`) con el bit Thumb que apunta dentro del código a
   un `PUSH {…, LR}` aún no compilado: 1.354 entradas en
   `symbols/AZLE_data_pointers.toml`, que cargan `tools/regen.*`. Otras tres
   tablas de salto automáticas sobredimensionadas a las que llegan se
   recortaron con `tools/audit_jump_tables.py` (ahora en
   `symbols/AZLE_symbols.toml`). El código pasó de ~33.900 a ~47.150
   funciones.
4. *La temporización del saludo por cable.* Las dos GBAs se quedaban en
   "Linking with other systems…" (paso 4 del lobby). Con la traza del cable:
   cuando el lobby pasa de transferencias sondeadas a transferencias por
   interrupción, el padre inicia una transferencia y ~5.450 ciclos después su
   inicialización del enlace (`0x0800C41C`) reinicia el SIO, y `0x0800C576`
   solo activa la IRQ del Timer3 que lanza las siguientes transferencias si
   SIOCNT ya no está ocupado. El tiempo del hub para dos GBAs a 115.200 bps
   es de 5.755 ciclos (tabla de mGBA: 36 bits más un timeout de ~512 ciclos),
   así que la transferencia seguía ocupada, el temporizador nunca se activaba
   y no se volvía a enviar nada. Medido: hasta 5.450 ciclos funciona; desde
   5.500 se atasca. El juego fija ahora 5.243 ciclos (solo los 36 bits) con
   `gba::GbaLinkHub::set_multiplayer_transfer_cycles()`, un parche local de
   GBARecomp (`patches/gbarecomp/0002-link-hub-transfer-time-override.patch`,
   redactado como el PR para upstream). Los emuladores comparten el problema
   (un fork de mGBA para libretro tiene una opción "Four Swords link
   assist").

**Pendiente:**

* La causa de fondo de la diferencia de tiempos: puede que el hardware real
  sea más rápido (GBATEK no da la duración del timeout) o que la CPU
  recompilada cuente pocos ciclos en esa ruta. Mientras no se sepa, el ajuste
  es un apaño para este juego.
* La misma prueba por el camino real de netplay (dos procesos por UDP en
  loopback y después las salas del launcher) y salir de una partida enlazada
  (sección 8.1). 3–4 GBAs se enlazan con el mismo valor: sección 10.

## 10. Multijugador local en pantalla dividida ✅ (2–4 jugadores)

**Resultado (23 oct 2026):** la pantalla de partidas (sección 8.1) tiene un
botón **Multiplayer** con dos opciones:

* **Local:** 2, 3 o 4 jugadores en este ordenador. Cada jugador elige una
  partida en uso o **Guest** (invitado), y un mando por su nombre; un jugador
  puede tener además el teclado. El juego ejecuta esas GBAs virtuales en este
  proceso con un cable `GbaLinkHub`, como `FourSwordsLinkProbe` (sección 9), y
  las muestra en una ventana redimensionable (distribución más abajo). El
  audio es el del jugador 1; el sonido de las demás GBAs se descarta. Salir de
  Four Swords vuelve al launcher; cerrar la ventana cierra el programa, como
  en un jugador.
* **Online:** vuelve al launcher, cuya pestaña Netplay tiene las salas
  (sección 4).

Lo mismo sin el launcher, para pruebas:
`FourSwordsRecomp --local 2,guest [--save-path x.sav] game.toml` (2–4
jugadores separados por comas, cada uno `1`–`3` o `guest`), más
`--local-scale fit|integer` y `--local-keyboard 1-4|none`. El runner es
`src/fs_local.cpp`. Se le pasa a `run_game()` como un lanzamiento
`RunOptions::netplay` sin red, así que el runtime sigue comprobando antes la
ROM, la BIOS y los ajustes de ventana. Ayudas de depuración:
`FSR_LOCAL_INPUTS` (un guion de botones de la sonda, sumado a los controles
reales), `GBARECOMP_FORCE_DRAWABLE=WxH` (distribuye la ventana como si tuviera
ese tamaño) y, con `--frames N`, `FSR_LOCAL_DUMP` (un BMP del último frame de
la ventana).

**Quién es el jugador N (16 nov 2026).** Un número es un jugador en todas
partes: el jugador N es la máquina N−1, el puerto N−1 del cable, la vista N de
la ventana y la entrada N−1 de las partidas y los mandos del plan; se oye la
GBA del jugador 1. El juego toma el número de jugador de cada GBA de su puerto
del cable (bits 4–5 de SIOCNT; el puerto 0 es el padre). Comprobado con
`FourSwordsLinkProbe` y cuatro GBAs: el lobby pone "YOU" sobre P1 en la
máquina 0, P2 en la 1 y P3 en la 2, y en la partida los botones de las
máquinas 0–3 mueven al Link verde, rojo, azul y morado.

En las pruebas con personas el orden salió invertido (dos jugadores: J1↔J2;
tres: J1↔J3; cuatro: J1↔J4 y J2↔J3). La sesión no está invertida (arriba). El
primer runner repartía los mandos en el orden de dispositivos de SDL:
`HostWindow` tomaba el dispositivo 0 para el jugador 1 y el dispositivo N−1
iba al jugador N. Un orden de dispositivos inverso al que esperan los
jugadores da exactamente esos tres resultados, y el orden de SDL depende del
controlador, no de la luz de jugador de cada mando. Esa es la causa probable;
**no está confirmada** en el equipo de los probadores (la máquina de
desarrollo no tenía ningún mando conectado). El arreglo no depende de ella:

* `fsr::local_pads()` ordena los mandos por su luz de jugador (el índice de
  jugador de SDL: la ranura XInput en los mandos de Xbox) y después por orden
  de conexión. El orden de dispositivos de SDL no se usa.
* La página Local muestra el mando de cada jugador por su nombre. Al mantener
  un botón, la fila de ese mando indica "pressed". Elegir el mando de otro
  jugador intercambia los dos.
* El mando propio de `HostWindow` se apaga (`set_gamepad_enabled(false)`,
  parche local 0003), así que ningún dispositivo puede mover a dos jugadores.
* Cada jugador conserva su dispositivo toda la sesión. Si se desconecta, el
  juego se pausa y la barra de título nombra al jugador. Un mando que se
  conecte después ocupa un puesto en espera: primero el del mando que tenía la
  misma luz de jugador, luego el de un mando del mismo modelo y, si no, el
  primer puesto en espera. Un mando que ya estaba conectado al empezar la
  sesión y no era de nadie nunca se entrega a nadie (puede tenerlo otra
  persona). La tecla de pausa anula la espera. `src/fs_pads.cpp`, comprobado
  con mandos virtuales de SDL por `tests/fs_pads_test.cpp` (19 nov 2026: dos
  de estas reglas se añadieron tras revisarlo; sin ellas la prueba falla).
* El teclado es de un jugador (el 1 por defecto, o de nadie), además de su
  mando. El stick izquierdo también funciona como cruceta.
* Las partidas y los invitados van por número de jugador; elegir mandos nunca
  los cambia.

**Opciones que se conservan entre ejecuciones (25 nov 2026).** Al pulsar
**Start** en la página Local se escriben el número de jugadores, el mando de
cada jugador, quién tiene el teclado, la escala entera y la vista 16:9 en
`fsr_local_settings.ini`, junto al ejecutable. Los cambios que se abandonan sin
pulsar Start no se escriben, y las partidas que juega cada uno no se guardan.
`src/fs_prefs.cpp`:

* Prioridad: argumento de la línea de órdenes (`--local-scale`,
  `--local-keyboard`, `--local-view`), después el archivo y después el valor
  por defecto. Start escribe lo que muestra la página, incluido un valor puesto
  por un argumento.
* `--local` nunca lee ni escribe el archivo, así que sus ejecuciones con guion
  y sus repeticiones no dependen de él. Tampoco las ejecuciones con `--slot` o
  con un argumento de guion (`--frames`, `--no-window`, `--rom` y similares).
  Una sesión netplay no escribe nada, pero si se inicia sin esos argumentos sí
  lee el archivo al arrancar, sin efecto en la sesión.
* Si falta el archivo o una clave, o un valor no es válido, vale el de por
  defecto. Dos jugadores con el mismo mando restablecen los cuatro; un teclado
  asignado a un jugador que no participa vuelve al jugador 1. Si falla la
  escritura, solo se avisa por stderr y el juego arranca. Borrar el archivo
  restaura los valores por defecto.
* **Limitación:** un mando se guarda como su posición en la lista
  ("Controller N", 1–16), no como un aparato. Si en la siguiente ejecución
  cambian las luces de jugador o el orden de conexión (más probable sin luz de
  jugador o con dos mandos del mismo modelo), un jugador recibe otro mando:
  comprueba los nombres y el indicador "pressed" antes de Start. Una posición
  sin nada conectado muestra "not connected" y ese puesto queda en espera.
* Otros límites, vistos al leer el código en la revisión (25 nov 2026, sin
  ejecutar):
  * Una posición guardada sin nada puede dejar sin usar un mando conectado: con
    el jugador 1 en "Controller 2" y un solo mando, ese mando se ignora toda la
    sesión si ningún jugador que participa tiene la posición 1, y el jugador 1
    espera otro. Un primer arranque con los valores por defecto se lo da al
    jugador 1. Reasígnalo en la página antes de Start.
  * Bajar el número de jugadores por debajo del que tiene el teclado, o un
    `--local-keyboard` que lo supere, hace que la página deje el teclado sin
    nadie (como antes), y ahora Start lo conserva. Al leer el archivo es
    distinto: vuelve al jugador 1.
  * Si se arranca solo por su nombre a través de `PATH`, el programa toma el
    directorio actual como carpeta del archivo, como hace el launcher con
    `config.ini`.
* Comprobado (25 nov 2026): `tests/fs_prefs_test.cpp`;
  `tests/fs_pads_test.cpp` (un plan leído del archivo, con mandos virtuales de
  SDL); el ejecutable con `--local guest,guest --frames 120`: un archivo con
  otros valores no se leyó (el registro de la sesión mostró los valores por
  defecto) y quedó sin cambios, los argumentos se aplicaron y no apareció
  ningún archivo cuando no lo había; dos ejecuciones de 60 frames con
  `--no-window` y sin `--local` dejaron el archivo sin cambios y no crearon
  ninguno.
* Pruebas manuales del mantenedor (25 nov 2026): el flujo con ventana desde el
  launcher, dos invitados y como máximo un mando (Xbox 360).
  * Correcto: las opciones se conservan al cerrar el programa; los cambios
    abandonados sin Start no se guardan; los valores por defecto sin nada
    guardado (2 jugadores, teclado en el jugador 1, escala entera desmarcada,
    3:2); se conserva el mando elegido; conexión tardía; detección y
    desconexión.
  * `--local-scale fit` sobre un `integer` guardado: el primer intento se dio
    por fallido; la repetición, con el mismo ejecutable, fue correcta (casilla
    desmarcada, `fit` escrito tras Start). Se desconoce la causa del primer
    resultado.
  * El orden de conexión se dio por correcto, pero con un solo mando, que no
    permite comprobar el orden entre varios.
* **Sin comprobar:** varios mandos (otro orden en la siguiente ejecución, dos
  del mismo modelo, uno guardado ausente), el indicador "pressed" (no se
  informó por separado), un reinicio del equipo, y `--local-keyboard` y
  `--local-view` en el flujo del launcher. Ninguna prueba cubre el uso del
  módulo en `src/main.cpp` (archivo antes que argumentos, guardado con Start),
  ni que un archivo anterior sobreviva a una escritura fallida.

**Distribución de la ventana y escalado (16 nov 2026).** `src/fs_layout.h`,
comprobado por `tests/fs_layout_test.cpp`. Todas las vistas tienen el mismo
tamaño y la proporción del original (3:2), y van juntas en el centro de la
ventana:

| Vistas | Posiciones |
|---|---|
| 1 | centrada (solo la distribución; aquí no hay modo de un jugador) |
| 2 | J1 a la izquierda, J2 a la derecha, centradas en vertical |
| 3 | J1 arriba a la izquierda, J2 arriba a la derecha, J3 abajo en el centro |
| 4 | J1 y J2 arriba, J3 y J4 abajo |

El lienzo son los propios píxeles de la ventana y cada frame de GBA se escala
directamente a su sitio, así que nada reescala la imagen después. No se
estira ni se recorta nada; el resto de la ventana queda en negro. Dos
escalas:

* **Ajuste** (por defecto): el mayor tamaño que cabe. Cada píxel original
  ocupa un bloque de píxeles enteros (la escala redondeada hacia abajo) y solo
  la fracción sobrante se mezcla en los bordes de los bloques; dentro de un
  bloque no se mezclan píxeles. Con una escala entera es repetición exacta de
  píxeles, y un ajuste a menos de dos píxeles de una escala entera la adopta.
* **Entera** (`--local-scale integer`, o la casilla): todos los píxeles del
  mismo tamaño, con bandas más grandes.

En una pantalla de 1920×1080: dos vistas miden 960×640 cada una, 4× exactos,
en los dos modos (las bandas de arriba y abajo son inevitables con dos vistas
3:2 lado a lado); tres o cuatro vistas miden 809×539 (3,37×) con Ajuste, o
720×480 (3×) con bandas laterales de 240 píxeles en escala entera. Entre las
vistas hay 2 píxeles de separación, salvo cuando eso costaría una escala
entera.

La pantalla completa usa siempre el modo del escritorio. La pantalla completa
exclusiva (`fullscreen = 2` en el launcher) cambiaba un monitor de 1920×1080 a
1024×768 con cuatro vistas (dibujadas a 2,13×) y a 1440×900 con dos: el modo
más cercano a la ventana, que el monitor reescala y, en 4:3, deforma (medido
con el primer runner, 16 nov 2026).

**Diagnóstico del cierre con cuatro jugadores (16 nov 2026).** No se ha
reproducido, así que **no está arreglado**:

| Ejecución | Resultado |
|---|---|
| `FourSwordsLinkProbe`, 2 / 3 / 4 GBAs, 3.100 frames, arranque en frío hasta el tutorial, cada GBA moviendo a su Link | sin error; hashes `39cc9470`, `e31f15aa`, `010a73b5` |
| Primer runner, en ventana, `--local 1,guest,guest,guest`, 3.100 frames, tres veces | código de salida 0 |
| Primer runner, pantalla completa exclusiva (el ajuste del launcher de los probadores), 4 y 2 jugadores, 600 frames | código de salida 0 (cambio de modo de arriba) |
| Runner nuevo, 2 / 3 / 4 jugadores, 3.100 frames | terminó con normalidad |

Lo que se encontró: cualquier error dentro del runner local (una entrada
nativa que falta, porque las sesiones enlazadas no tienen intérprete de
reserva; un error del cable; la ventana que no se abre) cerraba el programa
con una línea en stderr, que nadie ve cuando el juego se inicia desde el
launcher. Un error así es el tipo más probable de "cierre inesperado" en una
parte del juego a la que no ha llegado ninguna prueba, pero no se sabe cuál
ocurrió. Ahora el runner escribe, junto al ejecutable y sobrescribiéndolos en
cada sesión:

* `fsr_local_last.log`: versión, jugadores, partidas, mandos, tamaño de
  ventana, eventos de mandos y de guardado y, si hay un error, el frame, los
  bytes de modo de cada GBA y el mensaje (que también sale en un diálogo);
* `fsr_local_last.inputs`: los botones de cada jugador, en el formato de
  `FSR_LOCAL_INPUTS`;
* `fsr_local_last.sav`: el guardado compartido tal como lo encontró la sesión.

Para repetir una sesión: la misma lista de `--local`, `--save-path` sobre una
copia de ese `.sav` y `FSR_LOCAL_INPUTS` con ese archivo.

**Primer cierre cazado así (16 nov 2026).** Una partida de dos jugadores se
detuvo en el frame 11.684 con `multiplayer native dispatch entry is missing:
08009a90 (Thumb)`. `0x08009A08` es una tabla de 8 punteros Thumb *dentro de la
zona de código* (`0x08009A29`…`0x08009CA1`, a la que llega el `bx r4` de
`0x080099F8`). Sus destinos son casos de un switch, no funciones, y
`tools/scan_code_pointers.ps1` solo leía la zona de datos, desde `0x08138000`.
El script mira ahora también dentro de la zona de código: punteros sueltos con
la misma regla de antes (el destino es un `PUSH {…, LR}`) y tablas de cuatro o
más punteros Thumb seguidos con al menos tres destinos distintos, ninguno
dentro de la tabla y ninguno sobre ROM en blanco, que escribe como
`[[jump_table]]` con su tamaño. En esta ROM eso encuentra 22 tablas, de las
que esta era la única sin compilar, y ningún puntero suelto nuevo; el overlay
conserva sus 1.354 funciones y gana esa tabla (47.033 → 47.077 entradas Thumb
tras regenerar). Al repetir las entradas de la sesión sobre una copia de su
guardado, ahora pasa de ese frame y llega al 12.500 (donde se le dijo que
parase). Es una entrada que faltaba, no la prueba de que no haya más; no se
sabe si fue también el cierre con cuatro jugadores.

**Avisos sobre los gráficos (16 nov 2026).** Un probador vio colores lavados y
sprites que titilan respecto al original. Ninguno de los dos se ha reproducido
tal como se describió; lo que se sabe:

* *Colores, hecho:* `game.toml` fijaba `[video] screen = "frontlit"`, el modelo
  del motor para el panel con luz frontal de la GBA SP, que baja la saturación
  y sube el negro a propósito. Se aplica cuando nada lo anula; el launcher
  pasa su propio ajuste Screen (`raw` en el `config.ini` de la máquina de
  pruebas). `raw` son los colores de la PPU con la expansión exacta de 5 a 8
  bits. El mismo frame con cada modelo se ve claramente distinto (frontlit es
  el más pálido). El valor por defecto es ahora `raw`, así que un arranque sin
  el launcher muestra los mismos colores que con él; no está demostrado que
  esto fuera lo que vio el probador.
* *Colores y titileo, hecho:* la pantalla completa exclusiva pasaba la imagen
  por el escalador del monitor en un modo no nativo y la dibujaba a 2,13× con
  muestreo al vecino más cercano, que deja columnas de píxeles desiguales, así
  que todo lo que se mueve titila. Arreglado con la distribución de arriba.
* *Parpadeo, hecho:* el motor no espera al refresco del monitor
  (`GBARECOMP_VSYNC=1` lo activa); el monitor de pruebas va a 144 Hz y el
  juego a 59,73 Hz. Los frames crudos consecutivos de la PPU en la sala del
  tutorial solo muestran la animación propia de los sprites, sin parpadeo en
  frames alternos.
* *Sin hacer:* una comparación lado a lado con una referencia (la misma ROM
  USA en otro emulador sin corrección de color ni filtros, o la consola) en
  la misma escena; averiguar qué ajuste tenía el probador, qué sprites
  titilaban y dónde. Hasta entonces la causa de ese aviso sigue abierta. No se
  ha añadido saturación, interpolación ni mezcla de frames.

**Partidas (decidido el 23 oct 2026): fusión por ranura.** Si no, cada GBA
tendría su copia completa de la EEPROM del cartucho, y la última en escribir
el `.sav` borraría el progreso de las demás. En su lugar:

1. Sigue habiendo un solo `.sav` (sección 8.1). Cada GBA arranca con una
   copia, con el archivo actual del bloque de sistema (byte 4) puesto a la
   partida de su jugador. El hook de arranque de `--slot` deja entonces el
   byte 4 como está (`fsr::kBootSavedFile`), así que cada GBA arranca su
   propia partida.
2. Una partida la juega como mucho una GBA; la pantalla y `--local` rechazan
   repetirla. Hay 3 partidas y hasta 4 jugadores, así que el resto juega como
   **Guest**: un guardado de primer arranque (`Image::blank()` con la ROM del
   jugador) con una sola partida llamada `Guest2`…`Guest4`, que nunca se
   escribe en disco.
3. Cuando la EEPROM de una GBA se ha escrito y luego queda 60 frames sin
   cambios (el juego escribe una partida en muchos bloques de 8 bytes a lo
   largo de varios frames), y otra vez al salir, solo se copia al `.sav` la
   partida de esa GBA: los descriptores *i* (su parte de A Link to the Past) y
   4+*i* (su cabecera de Four Swords), cabeceras de estado y datos, en los dos
   espejos (`fsr::save::Image::copy_file()`). La firma, el bloque de sistema y
   las demás partidas quedan como están en disco.

`tests/fs_save_test.cpp` cubre `copy_file()` (se fusiona una partida y las
demás no cambian) y `set_current_file()` (byte 4 en los dos espejos, con la
suma válida al volver a cargar).

**Comprobado:**

* `--local 2,guest` con `tests/m3_two_gba.inputs`: las dos GBAs se enlazan y
  entran juntas en la partida, lado a lado, a velocidad real (2.800 frames en
  47,6 s, unos 59 fps).
* Cuatro jugadores (`--local 2,guest,guest,guest`) y tres
  (`--local guest,2,guest`) con los mismos botones en todas las GBAs: todos
  entran en la misma partida, y cada pantalla sigue a su propio Link.
* `FourSwordsLinkProbe` da el mismo hash final que en la sección 9.

**Hallazgo: 3–4 GBAs necesitaron el mismo tiempo de handshake.** Con los
tiempos de referencia (8.376 ciclos para tres GBAs, 10.486 para cuatro) todas
las GBAs esperan para siempre en "Linking with other systems…", igual que dos
en la sección 9. Con 5.243 ciclos se enlazan y juegan. En un cable real cuatro
GBAs tardan más que dos, así que esto apunta a nuestros tiempos en la ruta del
padre (la CPU recompilada llega demasiado pronto a `0x0800C576`) más que al
cable. `src/fs_boot.cpp` fija ahora 5.243 para 2, 3 y 4 GBAs. La causa de
fondo sigue abierta (sección 9).

**Comprobaciones para la primera versión de prueba (19 nov 2026,**
`playtest-rc1`**,** docs/PLAYTEST.es.md**).** Sin personas:

* Pruebas unitarias: `fs_save`, `fs_layout` y `fs_pads` (asignación de
  mandos con mandos virtuales de SDL) pasan.
* `FourSwordsLinkProbe` con `tests/inputs/` (de
  `tools/make_local_inputs.py`): guiones de identidad para 2, 3 y 4 GBAs, y
  sesiones de 24.000 frames con un recorrido aleatorio distinto por jugador.
  Estas se quedan en el primer piso del tutorial y lo recorren de su borde
  inferior al superior; la cámara de cada GBA sigue a su propio Link.
  Sesiones de 24.000 frames con cuatro GBAs en cada una de las otras cuatro
  fases, forzando la salida de piso con `0x03005050`, recorren sus tres
  pisos, una derrota del grupo y la vuelta a la selección de fase. Ninguna
  entrada nativa falta. Una parada (`02016d90 (ARM)`) la causó el recurso de
  prueba: la salida forzada cayó en la pantalla de selección de fase; sin
  ella la misma sesión termina.
* La sesión grabada de dos jugadores del usuario que se detuvo en el frame
  11.684 (`0x08009A08`, arriba) pasa de ese frame con esta versión.
* Salir: en el lobby enlazado, B pulsado dos veces por cualquier jugador
  llega al paso 7 del lobby y al gancho de salida; la sesión vuelve al
  launcher.
* Guardado: ninguna sesión automática hizo que el juego escribiera su
  EEPROM, ni siquiera tras un jefe y la fuente de hadas. La fusión de
  escrituras reales en el `.sav` sigue sin verse; la prueba con personas la
  comprueba (PLAYTEST §3 F).
* Rendimiento del ejecutable real en la máquina de desarrollo:
  6.000 frames de los guiones de recorrido aleatorio a 1920×1080
  (presupuesto: 16,74 ms por frame):

  | Jugadores | Vista | Trabajo por frame | Emulación | Frames fuera de plazo | Parones |
  |---|---|---|---|---|---|
  | 2 | 3:2 | 6,79 ms | 5,08 ms | 11 | 0 |
  | 2 | 16:9 | 8,61 ms | 6,88 ms | 11 | 0 |
  | 3 | 3:2 | 10,06 ms | 8,19 ms | 17 | 0 |
  | 3 | 16:9 | 12,78 ms | 10,85 ms | 25 | 0 |
  | 4 | 3:2 | 13,91 ms | 11,88 ms | 683 | 0 |
  | 4 | 16:9 | 17,89 ms | 15,68 ms | 3.859 | 201 |

  Dibujar cuesta menos de 1 ms y presentar unos 1,3 ms; el resto es
  emulación, una GBA tras otra en un solo hilo. Con cuatro jugadores en
  16:9 no se mantiene la velocidad completa en esta máquina (en torno al
  93 %); con cuatro en 3:2 sí, con algún frame mostrado tarde. Con cuatro
  jugadores conviene 3:2 (la página Local lo avisa).

* **Cuatro jugadores, primera optimización (26 nov 2026).** Medido en el
  ejecutable real: 7.800 frames de un guion fijo con cuatro invitados,
  1920×1080 sin bordes, sin sonido, sin vsync, la misma máquina y el
  ejecutable en la unidad del sistema. Emular las cuatro GBA en un solo hilo
  era el 88-90 % del trabajo, y 16:9 perdía el tiempo componiendo las imágenes
  de 284 columnas (6,9 de 21,4 ms de un frame de juego muestreado). El parche
  0005 deja de inicializar dos matrices de 1.280 elementos en cada línea.
  Ejecutable anterior y nuevo, alternados, media del trabajo por frame de tres
  pasadas cada uno:

  | Frames | Tramo | 3:2 antes → después | 16:9 antes → después |
  |---|---|---|---|
  | 601–2400 | lobby e inicio de fase | 11,21 → 11,30 ms | 14,60 → 13,66 ms |
  | 2401–5400 | juego en fase | 15,62 → 15,65 ms | 20,20 → 19,07 ms |
  | 5401–6600 | menú de objetos abierto | 15,19 → 15,26 ms | 19,99 → 19,06 ms |
  | 6601–7200 | juego en fase, 600 frames | 15,69 → 15,64 ms | 20,21 → 19,58 ms |

  Los frames 7.201-7.800 no tienen bloque en el registro de sesión y no están en
  la tabla. Cuatro jugadores en 16:9 siguen sin mantener la velocidad completa:
  2.992 de 3.000 frames de juego por encima de 16,74 ms (antes 3.000), faltan
  unos 2,3 ms de media (en torno al 88 % de la velocidad, estimado a partir del
  tiempo de trabajo). El último tramo ahorró menos (parejas 1,14, 0,39 y 0,36
  ms) que el juego en fase (1,22, 1,12, 1,05). Mismos parones (uno por pasada,
  en el arranque). Los peores frames sueltos quedaron cerca de los del
  ejecutable anterior salvo casos aislados, el mayor de 31,6 ms frente a 24,8 ms
  en el lobby en 16:9, en una de tres pasadas. Ese día no se midieron
  percentiles (ver la entrada siguiente). Salida comprobada sin cambios:
  compositor anterior y nuevo en 20.000 estados aleatorios; estado de sesión,
  las cuatro vistas y la ventana en los 7.800 frames en 3:2 y 16:9 con el
  prototipo del iris, sin publicar, desactivado y activado; y capturas de la
  ventana en cinco frames. La tabla anterior a esta entrada usa otro guion y no
  es comparable. La evidencia es solo local (`local/perf/`, sin commit).

  **Qué se compiló.** Todas las mediciones y comprobaciones en juego de esta
  optimización (esta entrada y la siguiente) salen de un árbol de trabajo que
  además llevaba trabajo sin publicar: un parche local del motor numerado 0004 y
  cambios en la vista 16:9 para un prototipo del iris de entrada de área,
  desactivado salvo que se diga. Los tiempos de estas entradas son los de ese
  árbol.

  **Validación de la pila confirmada (27 nov 2026).** El árbol tal como se
  confirma (parches del motor 0001–0003 y 0005, nada de ese trabajo) se exportó
  a una carpeta aparte, se preparó su motor con las órdenes del README y se
  compiló allí: CMake se detiene mientras falta 0005; el juego y la sonda de
  enlace compilan; `fs_save`, `fs_layout`, `fs_prefs` y `fs_pads` pasan. 6.052
  escenas construidas del compositor y 20.000 estados aleatorios dan salida
  idéntica antes y después de 0005 (ambos programas sin el único hook que solo
  declara 0004). Las repeticiones sin ventana (16:9 7.800 frames, 3:2 3.000)
  coinciden, frame a frame, en estado de sesión, vistas e imagen de ventana con
  las repeticiones de 0005 en el árbol mixto. El C++ generado y la salida de la
  BIOS se copiaron, no se regeneraron. Una compilación desde cero con el
  paralelismo por defecto agotó la memoria en la máquina de desarrollo (32 GB de
  RAM); terminó con `--parallel 6`. No se midió ningún tiempo, no se abrió
  ventana ni launcher y la sonda no se ejecutó. La evidencia es solo local
  (`local/commit-prep/`, sin commit).

* **Parche 0005: p99, picos y parones (27 nov 2026).** Dos ejecutables
  instrumentados (partes de cada frame acumuladas en memoria) que solo
  difieren en el objeto del compositor, mismo guion y condiciones, cinco
  pasadas por vista y ejecutable, alternadas. Criterio fijado antes: empeora
  si la media entre pasadas del p99 o del máximo de un tramo sube más que el
  mayor entre el rango de las pasadas anteriores y 0,4 ms, o si una pasada
  nueva tiene más parones (> 35 ms) que la peor anterior. No empeoró nada en
  ninguna vista. p99 del trabajo por frame, anterior → nuevo:

  | Frames | 3:2 | 16:9 |
  |---|---|---|
  | 601–2400 | 16,80 → 16,82 ms | 21,25 → 20,39 ms |
  | 2401–5400 | 18,11 → 18,30 ms | 23,21 → 22,17 ms |
  | 5401–6600 | 17,29 → 17,39 ms | 22,57 → 21,52 ms |
  | 6601–7799 | 18,05 → 18,42 ms | 23,22 → 22,19 ms |

  En 16:9 el compositor tardó 0,93-1,00 ms menos por frame en los cuatro
  tramos, con todas las pasadas nuevas por debajo de todas las anteriores; el
  trabajo medio bajó de 0,67 (menú) a 1,01 ms (juego 2401-5400). En 3:2 estas
  compilaciones mostraron un trabajo medio de 0,15 a 0,29 ms mayor con el
  objeto nuevo, fuera del compositor. La función modificada no se ejecuta en
  3:2 (según el código) y la pareja de ejecutables normales del 26 nov dio de
  −0,09 a +0,04 ms; la colocación del código o la variación entre ejecuciones
  son candidatas, ninguna demostrada. La comparación de máximos es débil: los
  frames lentos aislados de ambas compilaciones ensancharon sus márgenes hasta
  12,6 ms. Los mayores nuevos (34,0 y 27,3 ms) ocurrieron en una pasada de
  cinco, con la emulación ajena al compositor también más lenta; no está
  demostrado que vengan del cambio. Parones: uno en una pasada anterior,
  ninguno en las nuevas. El frame de 31,6 ms del lobby del 26 nov no se
  repitió. El frame 7.800 no se registra; Parsec y la grabación sin medir.

* **Cuatro jugadores, segunda optimización (parche 0006, 27 nov 2026).** Tras
  0005 el bucle de fondos regulares seguía siendo la mayor parte de componer la
  imagen ancha (unos 3,9 de 5,5 ms en juego en 16:9, estimado con las muestras
  del 26 nov). En las 240 columnas nativas de un fondo sin proveedor de
  coordenadas (aquí todos menos la capa del HUD, BG0) repetía la búsqueda en el
  mapa y la lectura del tile en cada píxel, y el 59 % de las filas de tile
  nativas de las cuatro capas estaban vacías en juego. 0006 lee la entrada del
  mapa y la fila del tile una sola vez por tramo de hasta ocho columnas y salta
  las filas vacías. Los márgenes, las capas con proveedor, la ruta de alta
  resolución y el renderizador 3:2 conservan el código anterior; según el código
  y los registros de llamadas descritos abajo, los proveedores se llaman igual.

  Los ejecutables normales con 0005 y con 0006 (ese prototipo desactivado),
  mismo guion y condiciones que la primera optimización, solo 16:9, tres pasadas
  cada uno, alternadas. Criterio fijado antes: al menos 0,8 ms menos de trabajo
  medio en juego y en el menú, con todas las pasadas nuevas por debajo de todas
  las anteriores. Cumplido.

  | Frames | Tramo | Trabajo por frame, 0005 → 0006 | Frames sobre 16,74 ms | Peor frame de cada pasada, 0005 | 0006 |
  |---|---|---|---|---|---|
  | 601–2400 | lobby y comienzo de fase | 13,97 → 12,83 ms | 189 → 124 | 23,4; 23,3; 23,5 | 23,3; 23,8; 23,4 |
  | 2401–5400 | juego en fase | 19,79 → 18,12 ms | 2.998 → 2.727 | 26,5; 26,0; 26,2 | 22,6; 25,8; 30,4 |
  | 5401–6600 | menú de objetos abierto | 19,71 → 17,71 ms | 1.200 → 1.083 | 23,3; 23,0; 28,8 | 20,6; 21,1; 21,7 |
  | 6601–7200 | juego en fase, 600 frames | 19,85 → 18,25 ms | 600 → 551 | 24,4; 24,6; 26,3 | 21,7; 21,9; 27,8 |

  Cuatro jugadores en 16:9 siguen sin alcanzar la velocidad completa: faltan
  cerca de 1,4 ms en juego y 1,0 ms en el menú. Parones: uno por pasada en los
  frames 1-600, en las seis pasadas, ninguno en el resto; el único frame de más
  de 33,5 ms de cada pasada es el 6 (peor de los frames 1-600: 50,4; 44,7;
  46,2 ms con 0005 y 45,4; 42,8; 54,3 con 0006). Ningún tramo empeora según la
  regla de máximos o parones de la comparación de 0005, pero en juego en fase una
  pasada nueva llegó a 30,4 ms y a 27,8 ms, por encima de cualquier pasada
  anterior en esos tramos; sin explicar. **El p99 no se midió.** El mismo
  ejecutable 0005 tardó 19,07 ms en juego y 19,06 en el menú el 26 nov y 19,79 y
  19,71 aquí (causa no estudiada): solo se comparan pasadas de una misma sesión.
  El ahorro es mayor que el del compositor medido solo (juego 1,46 ms, menú 1,63;
  una pasada sin ventana, con la caché caliente); no está demostrado por qué.

  Salida comprobada sin cambios frente a 0005: 6.052 escenas construidas (16 y
  256 colores, volteos, ventanas, mezcla, desplazamientos dentro de un tile,
  ambos extremos de la región nativa, final de la VRAM, filas transparentes,
  proveedores de coordenadas), con imágenes y secuencias de llamadas idénticas,
  y un modelo independiente de las columnas nativas en las escenas sin mezcla ni
  ventana OBJ; 17 fallos plantados en el código nuevo, todos detectados; 20.000
  estados aleatorios; repeticiones sin ventana con estado de sesión, cuatro
  vistas e imagen de ventana idénticos (16:9 7.800 frames; ese prototipo
  activado, y 3:2, 3.000 frames cada uno), en las que además la repetición 0005
  sin ventana coincidió en estado y vistas, no en la imagen de ventana, con las
  pasadas a pantalla completa del 26 nov; y tres capturas a pantalla completa
  del frame de 1920×1080 que el juego entrega a la ventana (frames 2.300, 3.000
  y 6.300; lo que llega al monitor no se captura). No cubierto: la ruta de alta
  resolución, un fondo ajeno, jefes y otras fases en juego, tiempos en 3:2,
  Parsec y grabación. Una revisión independiente de solo lectura, previa a la
  compilación, no encontró defectos en la ruta nueva; las debilidades que halló
  en las herramientas de prueba se corrigieron y no se volvieron a revisar, y al
  ejecutar las pruebas apareció otra (escenas de ventanas que repetían los
  mismos valores de registros), también corregida. La evidencia es solo local
  (`local/perf/opt2/`, sin commit).

  **Aceptado** por el responsable el 27 nov 2026, conforme a los criterios
  acordados antes y dentro de las condiciones probadas arriba. La aceptación no
  da por resuelto el rendimiento con cuatro jugadores (16:9 sigue sin alcanzar
  la velocidad completa) ni verifica que el p99 no tenga regresiones (no se
  midió); los picos aislados siguen sin atribución y lo listado como no cubierto
  sigue pendiente.

  **Qué se compiló.** Como 0005, 0006 se midió y se comprobó primero en un árbol
  con ese trabajo sin publicar (incluido el parche 0004 del motor). Su archivo
  de parche conserva una línea de contexto en lugar de tres para aplicarse sin
  0004, con las mismas líneas añadidas.

  **Validación de la pila confirmada (27 nov 2026).** El árbol tal como se
  confirma (0001–0003, 0005, 0006) se llevó a la misma carpeta aparte y se
  compiló de forma incremental: CMake se detiene mientras falta 0006; el juego y
  la sonda de enlace compilan y las cuatro pruebas `fs_` pasan. Las 6.052
  escenas y los 20.000 estados aleatorios son idénticos antes de 0005, con 0005
  y con 0006, y las repeticiones sin ventana de 0006 (16:9 y 3:2, misma
  duración) son idénticas a las de 0005 confirmado y a las de 0006 en el árbol
  mixto. Los fallos plantados no se repitieron y no se midió ningún tiempo: los
  tiempos de arriba son los del árbol mixto.

* Cada sesión local guarda ahora además `sessions/AAAA-MM-DD_HH-MM-SS/`
  junto al ejecutable (`session.log`, `inputs.inputs`, `start.sav`,
  `config.ini`, `keybinds.ini`), que nunca se sobrescribe. El registro
  empieza con el commit de la compilación y los parches del motor, escribe
  cada 600 frames el modo, el estado de fase, la fase, el piso y la cámara de
  cada GBA, y el tiempo de trabajo por frame.

**Fluidez tras la primera prueba manual (24 nov 2026).** La sesión (dos
jugadores, 16:9, 53.125 frames, 33 parones, picos de hasta 368 ms) se repitió
exactamente con su `inputs.inputs` y su `start.sav`. El registro de cada
ejecución lista ahora todo frame de más de 33,5 ms con cada parte y los
fallos de página que causó, y el tiempo entre presentaciones. Dos causas,
compartidas por 3:2 y 16:9:

* *Ritmo de frames.* El runner local esperaba con `sleep_until`, que en
  Windows despierta con el tic de ~15,6 ms del sistema: 16,74 ± 4,5 ms entre
  presentaciones, solo el 61 % de los frames entre 15 y 18,5 ms, y lo mismo
  con `GBARECOMP_VSYNC=1`. Ahora usa el `FramePacer` del motor, como el modo
  de un jugador: 16,78 ± 0,75 ms, el 99,4 % entre 15 y 18,5 ms, en 3:2, en
  16:9 y con vsync. El juego va a 59,6 fps en vez de 59,73 (un frame tardío
  nunca se compensa con uno corto).
* *Código leído del disco la primera vez.* El proyecto está en un disco duro
  de 5.400 rpm y el ejecutable son unos 111 MB de código. Ejecutado desde una
  copia hecha con E/S sin búfer (así nada de él está en caché), 84 frames
  pasaron de 33,5 ms, hasta 694 ms, todo en "emulación" y cada uno con
  160–300 fallos de página: la introducción, los cambios de zona, los primeros
  encuentros. `main()` pide ahora a Windows que lea toda la imagen en segundo
  plano al arrancar (`PrefetchVirtualMemory`): la misma ejecución en frío
  tiene 1 frame lento (el primero), con un peor caso de 42 ms.

**El registro de la sesión (24 nov 2026, segunda prueba manual).** Una
sesión de tres jugadores en 16:9 por Parsec se paraba una vez cada 600
frames: la línea de escena del registro tardaba entonces 20-140 ms en
"logging" (se vaciaba con `std::endl` en el hilo del bucle de frames, a dos
archivos del disco de 5.400 rpm, mientras OBS grababa en el mismo disco).
El registro y las entradas se ponen ahora en cola y los escribe un hilo
propio. Repitiendo los primeros 12.000 frames de esa sesión (3 jugadores,
16:9, mismas entradas, sin Parsec), alternando el ejecutable viejo y el
nuevo: "logging" como mucho 20,6 y 22,7 ms antes, 0,0 después; parones
(35 ms o más entre presentaciones) 19 y 28 antes, 3 y 1 después. El archivo
de entradas que escribe es idéntico byte a byte al de la sesión.

La sesión entera repetida sin Parsec ni OBS (ejecutable viejo): 13,66 ms de
trabajo por frame de media (emulación 11,63), 596 de 66.616 frames por
encima de 16,74 ms y 105 parones, más o menos uno cada 600 frames (la
línea del registro). La
sesión original, con Parsec y OBS en el mismo PC: 15,46 ms (emulación
12,73), 17.128 tardíos y 112 parones. Así que tres GBA en 16:9 caben en un
frame en este PC, con unos 2-3 ms de margen en una fase; los dos programas
juntos cuestan unos 1,8 ms por frame y retrasaron una cuarta parte de los
frames. No se midió por separado cuánto cuesta cada uno.

Sin explicar: un frame de 150 ms en una ejecución con caché, sin ninguna
parte medida lenta; no volvió a ocurrir. La sombra de Link, de la que se
dijo que parpadeaba, es del propio juego: su sprite (16×8, tile 769) solo
está en la OAM uno de cada dos frames, una técnica habitual en GBA para que
una sombra parezca transparente en una pantalla lenta. Se conserva. En un
monitor de 144 Hz cada frame de GBA dura 2 o 3 refrescos de forma
irregular, lo que puede hacer ese parpadeo de 30 Hz más visible que en la
GBA; es presentación, sin probar a otras frecuencias.

**Pendiente:**

* Ninguna ejecución de 2.800 frames escribe la EEPROM, así que la fusión solo
  la comprueban las pruebas unitarias. Falta una prueba real: terminar un
  nivel en una partida local y confirmar que las medallas y el progreso de
  esa partida llegan al `.sav`.
* El flujo con ventana (launcher → partidas → Multiplayer → Local) está
  compilado y sus piezas se han ejecutado, pero nadie lo ha recorrido aún con
  clics, y la elección de mandos nueva no se ha probado con mandos reales
  (orden, indicador "pressed", desconectar y volver a conectar). Actualización
  (25 nov 2026): el mantenedor lo recorrió con dos invitados y un mando; lo que
  fue correcto y lo que sigue sin probar está arriba.
* Una partida real con cuatro personas, y cualquier cosa más allá del
  tutorial con dos o tres.
* El juego en línea (`multiplayer_runner.cpp`, upstream) nunca escribe el
  `.sav` de un jugador, solo checkpoints de la pareja, así que el progreso en
  línea se pierde. El arreglo es el mismo que aquí, en el motor (un PR
  upstream).
* Lo elegido en la página Local se conserva entre ejecuciones (arriba), los
  mandos solo por posición; con mandos reales se ha probado con uno como
  máximo.
* Los botones del mando son fijos (la disposición estándar de SDL); solo el
  teclado sigue a `keybinds.ini`.

## 11. Pantalla ancha real 🔬 (hallazgos, 16 nov 2026)

Objetivo: una vista 16:9 que enseñe más mundo, conservando la imagen 3:2 como
opción. No una imagen estirada, recortada o con bandas. **Experimental**: el
multijugador local la ofrece como opción (`--local-view 16:9`, o la casilla de
la página Local), comprobada en el tutorial y en los tres pisos de las otras
cuatro fases, salas de jefe incluidas; 3:2 sigue siendo el
valor por defecto.

**Lo que da el motor.** La PPU puede dibujar columnas extra
(`set_view_margins`), los juegos aportan lo que va en ellas mediante
proveedores (`g_ws_tilemap_provider`, hooks de posición de BG y OBJ,
`g_ws_pillarbox`), y `GbaNetplayPresentation` es una PPU espejo por máquina
que solo existe en el anfitrión: la PPU real sigue en 240×160 y el espejo
nunca entra en un snapshot ni en un hash de estado. `widescreen = 0` en
`game.toml` no activa nada de esto por sí solo.

**Prototipo.** `FourSwordsLinkProbe --wide 284` da a cada máquina un espejo de
284 columnas sin proveedor y guarda las dos imágenes. Resultados en la
ejecución del tutorial con cuatro GBAs:

* El hash de la sesión es el mismo con y sin los espejos (`010a73b5`): una
  presentación más ancha no llega a la lógica del juego, a las colisiones ni
  al enlace.
* En la partida, BG0–BG3 son todos mapas de texto de 256×256 (`BGxCNT` =
  `1F0C`, `1D05`, `1C02`, `1E07`). El hardware tiene 16 píxeles más allá de
  los 240 de pantalla; 284 necesita 44. Los márgenes enseñan el borde opuesto
  del mapa, enrollado, no la sala.
* Los corazones, el contador de rupias y el icono del objeto conservan sus
  coordenadas de 240 de ancho, así que quedan dentro de la imagen en vez de en
  sus bordes.
* La cámara se detiene en el borde de la sala calculado para 240 píxeles.

**Lo que necesita una adaptación real,** por orden:

1. El mapa de tiles de la sala en RAM (los mapas del hardware son solo una
   ventana deslizante sobre él) y un proveedor de tilemap que lo lea para las
   columnas de margen. La referencia son los nombres de *The Minish Cap*
   (`zeldaret/tmc`); solo direcciones y nombres.
2. El HUD llevado a los bordes de la imagen ancha con los hooks de posición
   de OBJ/BG, solo en el espejo.
3. Una regla para las salas más estrechas que la vista y para los topes de la
   cámara: enseñar lo que existe y bandas para el resto.
4. Los sprites cerca de los bordes. El juego decide qué objetos existen según
   su propia vista de 240; pueden aparecer de golpe dentro de los márgenes.
   Enseñarlos antes es cambiar la lógica del juego, y eso no puede pasar:
   todas las GBAs de una sesión tienen que calcular lo mismo.
5. Título, lobby, menús, presentación de fase y escenas siguen en 3:2 con
   bandas (`g_ws_pillarbox`), y se listarán aquí cuando se conozcan.

**Primera versión que funciona (16 nov 2026).** `src/fs_wide.cpp` es la
política de vista del juego; `src/fs_local.cpp` da a cada GBA un espejo de 284
columnas cuando se elige 16:9, y `FourSwordsLinkProbe --wide 284 --room 1`
hace lo mismo sin ventana. Lo que lee, todo encontrado comparando los mapas de
tiles del hardware con la RAM (`--dump 1` escribe la memoria de cada GBA en
cada frame de `--shots`):

| Dirección | Qué es |
|---|---|
| `0x03000470`, `0x03000472` (u16) | Cámara X e Y: el píxel del mundo en la esquina superior izquierda de la pantalla. BG1 y BG2 se desplazan con sus 9 bits bajos |
| `0x03000478`, `0x0300047A` (u16) | Ancho y alto de la fase en píxeles (1008×1008 en el tutorial) |
| `0x020031D0` | Entradas de tile de BG1 (capa superior) para toda la fase: 128×128 entradas de hardware, `0x100` bytes por fila |
| `0x02016D90` | Lo mismo para BG2 (capa inferior) |

En el tutorial, con cuatro GBAs, los 30×20 tiles visibles de las dos capas
coinciden con esos búferes entrada por entrada (600 de 600) en todas las
capturas, y la fase entera se puede dibujar a partir de ellos.

* Paso 1 ✅: las columnas de margen de BG1 y BG2 salen de esos búferes, dentro
  del tamaño de la fase. BG0 (el HUD y el texto) y BG3 no dibujan nada en los
  márgenes.
* Paso 3 ✅ (horizontal): donde la cámara se detiene en el borde de la fase,
  las 240 columnas nativas se deslizan hacia ese lado de la imagen en vez de
  dejar un margen vacío. El deslizamiento sigue al registro de scroll de BG2,
  que es con lo que se dibuja el frame; la variable de la cámara va un frame
  por delante mientras la cámara se mueve. Comprobado en el borde izquierdo de
  una fase: la imagen nativa queda en la columna 0, en la 1 con la cámara en
  X = 1, y en la 22 en campo abierto, idéntica píxel a píxel al frame de 240.
* Bordes verticales: la vista no es más alta que la original, así que el
  propio tope de la cámara arriba y abajo ya mantiene todas las filas dentro
  de la fase, y las columnas de margen usan las mismas filas. No se ha
  cambiado nada para ellos. Esto se deduce del código; la sesión grabada nunca
  llega a un borde superior o inferior (la Y de la cámara se queda entre 84 y
  748 de 0–848).
* Paso 5 ✅ hasta donde llega la sesión grabada. Fuera del modo de juego 2
  (título, lobby, pantallas de partidas y menús) los márgenes quedan en negro.
  Dentro del modo 2, el byte de `0x03005050` es el estado propio de la fase: 8
  entrar en una zona, 9 juego, 10 salir de una zona, 1–7 cargar la siguiente,
  11 un jugador caído (`FourSwordsLinkProbe --map-log F` lo escribe en cada
  frame, con la cámara y cuántos tiles en pantalla difieren de los búferes):
  * Juego: la pantalla enseña siempre lo que hay en los búferes. Como mucho
    difieren 44 de los ~600 tiles de una capa, durante un frame, cuando el
    juego cambia parte del mapa.
  * Salir de una zona: el fundido es una mezcla, y los márgenes se funden con
    ella.
  * Carga (91 frames): la pantalla está en negro y no coincide con nada. Los
    márgenes solo se dibujan mientras no difieran más de 150 tiles de ninguna
    de las dos capas, así que aquí, y en cualquier pantalla que use BG1 y BG2
    para otra cosa, la imagen es 3:2 con bandas negras.
  * Entrar en una zona: el juego abre la imagen con una ventana que crece. Una
    fila de margen aparece cuando la ventana cubre toda esa fila de la imagen
    nativa, así que los márgenes se abren un poco después que el centro. Nunca
    enseñan la sala antes que el efecto.
  * Jugador caído y cuadros de texto: como en juego; el HUD conserva su
    posición de 240 mientras hay un cuadro de texto abierto (paso 2).
* Paso 2 ✅: el HUD es BG0, sin desplazamiento: el contador arriba a la
  izquierda, los corazones arriba en el centro, el marco del objeto arriba a
  la derecha y las rupias abajo a la derecha, más un sprite de prioridad 0, el
  icono del objeto. El grupo izquierdo se dibuja en el borde izquierdo de la
  imagen, el derecho en el borde derecho y los corazones siguen en el centro;
  un sprite de prioridad 0 cuyo centro cae sobre un tile del HUD se mueve con
  ese tile. Esto solo ocurre mientras BG0 contiene el HUD y nada más (ninguna
  ventana activa, BG0 sin desplazamiento, tiles solo en los sitios del HUD,
  ningún grupo a caballo de un corte). Si no, por ejemplo con un cuadro de
  texto abierto, el HUD se dibuja donde lo pone la pantalla de 240, así que el
  cuadro nunca se parte; por eso el HUD se mueve 22 píxeles hacia dentro
  mientras hay un cuadro abierto. Visto en los dos pisos del tutorial, con y
  sin cuadros de texto.
* Paso 4 ✅ para la vista de 284 columnas: el juego no corta los sprites en
  el borde de la pantalla. En una sesión grabada de dos jugadores (12.500
  frames, 620.000 sprites del mundo; `FourSwordsLinkProbe --oam-log F` escribe
  la cámara y todos los sprites de cada frame) dibuja todo objeto cuyo borde
  izquierdo esté entre −80 y 303 aproximadamente; ningún sprite tiene una X de
  9 bits entre 304 y 415. La vista enseña las columnas −22 a 261, así que todo
  lo que puede enseñar ya está en la OAM. Había una cosa mal: la X de la OAM
  tiene 9 bits, así que un objeto en 256–303 lo lee el hardware como
  −256…−209 y faltaba en las últimas 6 columnas del margen derecho (hasta 28
  cuando la imagen se desliza en el borde de una fase) hasta que bajaba de
  256. La vista lee ahora las X de 256 a 359 como positivas. Comprobado
  dibujando los mismos frames grabados con y sin la regla: los únicos píxeles
  que cambian son esos sprites, en las últimas columnas, y el hash de la
  sesión es el mismo. Queda abierto: un sprite de 64 píxeles de ancho puede
  seguir apareciendo tarde por la izquierda cuando la imagen se ha deslizado
  del todo (necesitaría una X menor que −80), y no se sabe si el juego crea o
  quita objetos por distancia dentro de este rango.
* El hash de sesión de la ejecución de la sonda con cuatro GBAs es el mismo en
  3:2 y en 16:9 (`010a73b5`).

**Las demás fases (16 nov 2026).** La sesión grabada solo cubre el tutorial,
"Chambers of Insight", y su segundo piso (una nota anterior llamaba a ese piso
"la fase siguiente al tutorial"; no lo es). Con una partida nueva no se puede
elegir otra cosa, así que a las demás fases se llegó escribiendo en la RAM
desde la sonda. Cómo se elige una fase:

| Dirección | Qué es |
|---|---|
| modo 5 | "CHOOSE A STAGE", entre el lobby y la fase. Con una partida nueva el cursor solo tiene Chambers of Insight |
| `0x03006C81` (u8) | La fase elegida en esa pantalla, 0–3 |
| `0x03006C82` (u8) | Distinto de cero: se juega el tutorial, se haya elegido lo que se haya elegido. `0x08012C5E` guarda 4 en el byte de fase cuando está puesto, y si no la fase elegida |
| `0x03006C84` (u8) | Piso, desde 0 |
| `0x03006C87` (u8) | La fase en juego: 0 una cueva con agua, 1 lava, 2 un palacio en el cielo, 3 bosque, 4 Chambers of Insight (nombradas aquí por su aspecto) |
| bloque `0x03000420` | Lo rehace `0x0802C89C` en cada piso: `+9` el juego de tiles del piso, `+0xB` el número de piso que enseña el HUD |

`FourSwordsLinkProbe --poke F:DIR:BYTE,...` escribe un byte en la RAM de todas
las GBAs antes del frame F. Manteniendo `0x03006C82` a 0 y `0x03006C81` a 0–3
del frame 1.945 al 2.110 (la pantalla del mapa y la confirmación) se carga
cada una de las cuatro fases en dos GBAs. Es solo un recurso de prueba: se
salta la regla del propio juego de que el tutorial va primero, y nada en el
juego lo hace.

En cada una de las cuatro, moviendo a los dos jugadores durante 2.650 frames:

* los tiles en pantalla coinciden con los búferes en todos los frames, en las
  dos GBAs (ningún frame con un solo tile distinto), así que todas las fases
  guardan su mapa en los mismos dos búferes; las cuatro miden 1008×1008;
* la imagen nativa dentro de la ancha es idéntica al frame de 240;
* aparecen en pantalla los bordes de fase a los que la grabación nunca llegó:
  el inferior (cámara Y = 848, cueva), el izquierdo (cámara X = 0, palacio:
  imagen nativa en la columna 0) y el derecho (cámara X = 768, bosque: imagen
  nativa en la columna 44, sin columna vacía);
* el HUD queda en los bordes de la imagen.

**Pisos posteriores y jefes (16 nov 2026).** Escribir 10 (salir de una zona)
en el byte de estado de la fase, `0x03005050`, durante el juego hace que el
juego salga del piso y cargue el siguiente por su propio camino, igual que
cuando los jugadores llegan a la salida: el byte de piso sube y el piso
siguiente se genera y se carga. Hecho en los frames 2.600, 3.500 y 4.400 en
cada una de las cuatro fases (de nuevo un recurso de prueba: el piso no se
juega). Cada fase tiene tres pisos, el tercero con su jefe;
`FourSwordsLinkProbe --map-log` escribe ahora también la fase y el piso.

* En los pisos 2 y 3 de todas las fases, en juego, los tiles en pantalla
  coinciden con los búferes en todos los frames, y la imagen nativa dentro de
  la ancha es idéntica al frame de 240 en todas las capturas.
* Salas de jefe: el jefe del bosque y la sala del jefe del palacio, con su
  cuadro de texto y con el HUD oculto durante la escena, dibujan su sala real
  en los márgenes. No se ha luchado contra ningún jefe: las capturas son de
  los primeros segundos en la sala.
* Hay un borde superior en pantalla en el segundo piso de la cueva y del
  bosque (cámara Y = 24, X = 0: imagen nativa en la columna 0).
* Carga de un piso: la pantalla está en negro y los márgenes con ella, como
  entre los pisos del tutorial.
* Tras el piso del jefe del bosque el juego entra en el modo 4, una fuente de
  hadas. Su sala mide exactamente una pantalla de ancho (cámara X = 32, y más
  allá solo hay un relleno liso), así que no hay nada real que enseñar a los
  lados: se queda en 3:2 con bandas negras, como todos los modos distintos del
  2. Al probarla en ancho salían dos bandas verdes lisas con los árboles
  cortados en el borde antiguo, así que se dejó como estaba.
* Forzar la salida por tercera vez, en el piso del jefe, solo avanzó en el
  bosque; en las otras tres el juego se queda en el estado de salida.

Sin comprobar: un combate contra un jefe y lo que un jefe le haga a la imagen
(temblores, destellos, sprites grandes o que giran), una fase terminada
jugándola, el principio de una fase tal como lo enseña el juego sin la
elección forzada, un HUD con más corazones o un contador de rupias más largo
que los de una partida nueva, el juego con personas y la velocidad en una
máquina más lenta.

La distribución de la ventana recibe el tamaño de la vista: cuatro vistas de
284×160 llenan una pantalla de 1920×1080 (957×539 cada una).

**Velocidad (19 nov 2026).** En 16:9 cada GBA se dibujaba dos veces: con su
propia PPU a 240 columnas y con el espejo a 284. Ahora la PPU propia de la
GBA conserva su temporización y sus registros pero deja de dibujar
(`set_rasterization_enabled(false)`, como en el juego en línea); la memoria de
cuatro GBAs es idéntica byte a byte con y sin ello. Lo que queda es el
compositor ancho del motor: cuatro GBAs necesitan 12,0 ms por frame con un
espejo de 240 columnas y 15,2 ms con uno de 284 (sonda, sin ventana; los
proveedores del juego añaden 0,6 ms). Por eso cuatro jugadores en 16:9 van a
un 93 % de la velocidad en la máquina de desarrollo, y la página Local lo
avisa; dos y tres jugadores mantienen la velocidad completa (tabla en la
sección 10).

**Tras la primera prueba manual (24 nov 2026).** Una sesión de dos jugadores
de 53.125 frames en 16:9, repetida exactamente con su `inputs.inputs` (las 88
instantáneas de escena coinciden), mostró dos defectos de la vista ancha,
ambos corregidos:

* *El HUD saltaba.* La regla anterior era de todo o nada: cualquier tile de
  BG0 fuera de los sitios del HUD devolvía todo el HUD a su posición de 240.
  Pasaba en el 38 % de los frames de juego: con cada "+20" de rupias (dos
  segundos, justo encima del contador), con cada mensaje ("You lose 50
  Rupees!", "A Rupee Wraith appeared!") y en todo el piso del jefe, cuyo
  contador ("x2 2132") empieza una columna más a la izquierda. Ahora cada
  celda de BG0 se coloca por separado en cada frame: en las cuatro filas de
  arriba, un grupo que empieza a la izquierda va al borde izquierdo, los
  corazones siguen en el centro y el grupo de la derecha va al borde derecho;
  en las cinco filas de abajo, el grupo que llega al lado derecho (contador,
  avisos) va al borde derecho; todo lo demás (mensajes, menús) sigue con las
  240 columnas nativas, alineado con el mundo y sus sprites. Un grupo es una
  serie de celdas usadas con, como mucho, una celda vacía dentro.
* *Bloques negros junto al menú.* El menú de pausa (L mantenido) se dibuja
  dentro de WIN1 (x 80–160, y 40–120), con WINOUT mostrando el mundo. El
  motor pinta en negro una fila de margen cuando la ventana no es uniforme a
  lo largo de ella. Mientras haya ventanas y WINOUT muestre BG1 y BG2, los
  márgenes se tratan ahora como fuera de toda ventana
  (`g_ws_authored_margin_layers`), así que decide WINOUT, como junto al menú
  en la GBA. El efecto de entrada a una zona tiene WINOUT = 0 y conserva los
  márgenes en negro.

Comprobado desde estados guardados de la sesión: el menú abierto en el borde
derecho de la fase, en el izquierdo y caminando (el menú no pausa el juego),
mensajes, el piso del jefe y el efecto de entrada a una zona. El hash de
sesión con cuatro GBAs no cambia (`2cc03dd9`). Sin ver: el mensaje "P1 is
down!" (no está en la grabación).

La misma sesión mostró además tirones en las dos vistas. No eran de la vista
ancha: el ritmo de frames y el código leído del disco la primera vez
(sección 10).

**Bandas (24 nov 2026).** Las pantallas que se ven en 3:2 dentro de la vista
16:9 (título, lobby, selección de fase, fuente de hadas, cargas) tenían
bandas negras, que se confundían con la propia imagen y hacían brusco el
cambio de forma. La ventana rellena ahora esas bandas con un gris oscuro fijo
(RGB 34, 34, 38; `kWideBandColour` en `src/fs_wide.h`), así que cada vista
conserva su forma 16:9. Solo se rellenan las bandas: `fsr::wide_bands()` es
cierto cuando la propia vista ancha decidió que el frame no es una fase; el
negro que viene del juego (el efecto de entrada a una zona, con WINOUT = 0)
sigue negro. Comprobado en el ejecutable en el lobby, la selección de fase,
la entrada a una zona y el juego.

**El contador de rupias junto a una pista (24 nov 2026, segunda prueba
manual).** La sesión de tres jugadores del 24 de noviembre (66.617 frames) se
repitió en `FourSwordsLinkProbe` registrando en cada frame dónde quedaba el
HUD (`--map-log` con `--wide` termina ahora con `fsr::wide_hud_groups()`:
cada tramo de casillas de BG0 y adónde fue, tomado del mapa con el que se
dibujó el frame). Durante el juego solo un grupo cambió de sitio: el
contador de rupias. Las pistas de una línea de la fase del bosque ("Pull them
both to reveal the ...", un recuadro de tres filas en las columnas 0-21)
terminan una casilla antes del contador (columnas 23-28), el hueco de una
casilla los unía y el contador pasaba a las columnas nativas con el
recuadro, 22 columnas hacia dentro, unos 5 s en cada una de 12 pistas (3.789
frames por jugador). Un tramo que en conjunto no es un grupo del HUD se parte
ahora en un hueco cuando la pieza de su extremo sí lo es por sí sola; el
recuadro sigue con la imagen y el contador en el borde. Tras el arreglo,
ningún grupo del HUD cambia de sitio mientras sigue en pantalla en toda la
sesión, salvo dos frames de J2 en los que un recuadro grande, al abrirse y
cerrarse, toca sin hueco el aviso "+20" (13.700 y 58.614). Imagen:
`build/diag/playtest-fixes/hud-hint-before-after.png` (3:2, 16:9 antes, 16:9
después, frame 52.410).

**El iris de entrada a una zona en 16:9 (24 nov 2026).** El iris triangular
(WIN0 reescrito en cada línea, WINOUT = 0, frames 2.040-2.123 de esa sesión)
se dibuja exactamente igual que en 3:2 dentro de las 240 columnas nativas.
En los márgenes, el motor solo prolonga una línea cuando sus 240 píxeles
tienen el mismo control de ventana (`gba_ppu.cpp`, la regla para los
proveedores sin márgenes propios), así que mientras el triángulo es más ancho
que la pantalla los márgenes se abren fila a fila en rectángulos en vez de
seguir sus bordes, durante los últimos 30 frames más o menos. Alternativas,
aún sin elegir: dejar los márgenes negros todo el iris; extrapolar a los
márgenes los bordes de la ventana de cada línea (un cambio del motor); o
mantener las filas actuales.
