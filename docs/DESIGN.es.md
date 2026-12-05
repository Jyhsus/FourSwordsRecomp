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

* pide la **ROM USA** y la **BIOS de GBA**, comprueba el SHA-1 y las recuerda
  (desde el 30 nov 2026 la compilación por defecto solo pide la ROM, sección 8.2);
* ajustes (vídeo, audio, controles) y pestaña **Netplay** (crear/unirse, 2–4 jugadores);
* **Multijugador local** (pantalla dividida, sección 10) y **Netplay** ✅,
  desde la página Inicio de Sala a partir del 28 nov 2026 (sección 12; en la
  beta de multijugador local, Netplay y Un jugador muestran «Muy pronto»); 📋 "Un
  jugador (estilo Anniversary)";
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

**Modelo decidido** (*ampliado el 1 dic 2026 con una cuarta partida, más abajo*)**:** un solo `.sav`. Las 3 ranuras originales del cartucho son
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
sobre la firma y luego sobre los datos; para el juego no existe una cabecera
válida con suma 0 (*suma de comprobación cero*, más abajo). Cabecera de partida: `+0x04` = `0x11`,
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
`saves/four_swords_usa.sav` de game.toml junto al `.toml`; si no (cambiado el 2 dic
2026) `saves\four_swords_usa.sav` dentro de la carpeta del programa; antes, el nombre
de la ROM con `.sav` junto a la ROM. Un guardado que una compilación anterior dejara
junto a la ROM no se lee ni se mueve. La partida 4 es `<guardado>.file4.sav`. La carpeta
se crea cuando hace falta; si no admite escritura, la página Local muestra la ruta y el
motivo y desactiva Empezar, y un fallo durante la partida va al título de la ventana y
al diálogo de progreso sin guardar.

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

**Una cuarta partida (1 dic 2026).** El responsable pidió cuatro guardados.

*Dónde está el límite de tres.* En el formato y en el juego, no solo en el
launcher: la tabla de descriptores de arriba tiene exactamente tres entradas de
archivo de cada tipo y el bloque de sistema; con las cabeceras de estado llenan los
primeros `0x1000` bytes de la EEPROM de 8 KiB (libre: `0x0D0`-`0x0DF`) y la segunda
mitad es su espejo, así que no cabe otro archivo de `0x480` + `0x40`. El archivo
actual del bloque de sistema selecciona los descriptores *i* y 4+*i*: un cuarto
índice caería en el descriptor del propio bloque de sistema. El juego no se cambió.

*Modelo.* Las partidas 1-3 siguen en el `.sav` del cartucho, en su formato. La 4 es
un segundo `.sav` del mismo formato a su lado, `<nombre>.file4.sav`, del que solo se
usa la primera ranura (`fsr::save::place()` en `src/fs_save.cpp`). El `.sav`
principal nunca se escribe por la partida 4; otro emulador ve las partidas 1-3, y
puede abrir el segundo archivo como un guardado de cartucho con una partida. Copiar
o respaldar los guardados debe llevar los dos. Crear, renombrar y borrar son las
mismas escrituras que en las demás (borrar marca `DelF`; el segundo archivo no se
elimina). Si el segundo archivo no se puede leer, su fila queda desactivada y nunca
se sustituye. En local, la GBA que juega la partida 4 arranca desde ese `.sav` y
solo se fusiona su primera ranura; las sesiones lo conservan como `start.file4.sav`
y `fsr_local_last.file4.sav`, los nombres que busca una repetición. Las tarjetas, la
lista de `--local` (1-4) y la asignación por defecto ofrecen las cuatro. **Un
jugador (`--slot` y Jugar en la pantalla de partidas) sigue con las partidas 1-3**;
un jugador está cerrado en la alfa. El panel original del launcher (importar o borrar
el guardado) actúa solo sobre el `.sav` principal. A 800×600 las filas de la pantalla
de partidas ceden altura para que quepan cuatro.

**Comprobado (1 dic 2026, Windows).** Compilación; nueve pruebas `fs_`, con
`fs_save` cubriendo ahora el segundo archivo y que el `.sav` principal queda igual
byte a byte. Sobre una copia del guardado del responsable, launcher oculto, con
clics: añadidas las partidas 2 y 3 (tres en uso), creada la 4, renombrada, elegida
en cada una de las cuatro tarjetas, con el `.sav` principal idéntico en todo momento.
Cuatro sesiones enlazadas de 1200 fotogramas (driver de vídeo `dummy`, sin audio):
partidas 4,1,2,3 con un **gancho de prueba temporal en lugar de un guardado del
juego** (renombra una partida en la EEPROM de esa GBA; la fusión normal sigue desde
ahí), una vez en la partida 4 y otra en la 1; un proceso nuevo con las partidas
1,2,3,4 leyó los nombres nuevos en la memoria de los propios juegos (bloque de
sistema), así que la partida 4 volvió; tras borrar la 4 en la pantalla de partidas,
las partidas 1-3 quedaron idénticas byte a byte, se reabrieron y se jugaron, y
`--local` rechazó la partida 4; una sesión con la compilación limpia dejó los dos
archivos sin cambios. Gancho retirado. Evidencia: `local/prueba-cuarta/` (fuera del
repositorio).

**Sin comprobar:** el juego escribiendo su propio progreso en la partida 4 (no se
jugó ninguna fase); Empezar desde el launcher hasta una sesión con la partida 4 (las
sesiones se lanzaron con `--local`); una persona; un mando físico; la pantalla de
partidas independiente; un jugador; un segundo archivo dañado dentro del programa;
Linux. Sin revisión independiente.

**Suma de comprobación cero: el juego descarta la partida (hallado y corregido el
1 dic 2026).** Una partida cuya suma de cabecera salía exactamente `0x0000` cargaba
en el launcher, pero el juego la rechazaba al arrancar desde ese guardado, y el
multijugador local fusionaba eso, así que la partida desaparecía. Visto con una
partida llamada `Dos` creada en el launcher: parte de la firma `0x889B` + datos
`0x7765` = `0x10000`. Mismo resultado en la ranura 2 y en la 3, también con la
compilación anterior a la partida 4; la misma partida renombrada `Duo` (`0x0614`)
sobrevivía.

*Causa* (leída el 1 dic 2026 en las rutinas de guardado recompiladas, con permiso
del responsable solo para esas). La rutina de estado de cabecera `0x08067F28` solo
acepta una cabecera `S4FT` si `suma + -suma`, sumadas en 32 bits, es `0x10000`;
con suma 0 los dos campos son 0, así que la cabecera no es válida ni `INIT`/`DelF`
(que exigen `0xFFFF` en ambos). La comprobación contra los datos (`0x08067E18`) sí
la aceptaría. La rutina de escritura (`0x08067BBC`) guarda cualquier suma, también
0, así que según ese código el propio juego puede escribir una partida que luego
rechaza; sin probar en hardware ni en la pantalla de nombre del juego. Al rechazar
una partida al arrancar, el juego marca `INIT` en **las dos** partes de esa
partida, Four Swords y A Link to the Past, y deja los dos bloques de datos
(observado con una parte de A Link to the Past inventada).

*Corrección* (`src/fs_save.cpp`):

* Ninguna cabecera escrita por el producto queda con suma 0: antes se cambia el
  byte `+0x0F` de los datos, lo que siempre da otra suma (`Dos`: `0x0100`). En una
  cabecera de partida es el segundo cero que sigue a un nombre de 6 caracteres, así
  que el nombre elegido se conserva y sigue terminado; renombrar vuelve a escribir
  el campo entero. En el bloque de sistema es el último byte del nombre, que el
  juego copia de nuevo desde la partida al arrancar (sin ejercitar: no se ha dado
  ningún bloque de sistema con suma 0). El formato no cambia, pero la pantalla de
  nombre del juego nunca pone ese byte. No ha hecho falta rechazar nada.
* Al cargar se recupera, en memoria, una partida (o bloque de sistema) que el juego
  perdería: una cabecera todavía `S4FT` con 0/0, o una cabecera de partida ya
  `INIT` sobre datos con nombre cuya suma es 0. Las borradas (`DelF`) no se tocan.
* El disco solo cambia con la siguiente escritura, y antes se copia el `.sav` tal
  como estaba a `<nombre>.before-repair.sav` (`-2`, `-3`… si ya existe); si la copia
  falla no se escribe nada. Los bytes nuevos van a `<nombre>.sav.tmp`, que se vacía y se
  cierra; el `.sav` solo se reemplaza si eso salió bien (2 dic 2026: antes no se comprobaba el
  cierre, lo halló la revisión; ahora se borra el temporal si falla). En una sesión local, una
  escritura fallida conserva el progreso, vuelve a intentarlo tras el siguiente momento de calma y
  muestra un solo aviso (título de la ventana y cabecera del menú de pausa) hasta guardarlo;
  probado por unidad en `store()` (fallos forzados de copia y cierre, un temporal inutilizable).
  Una GBA cuya EEPROM no se puede leer conserva también su marca pendiente. Salir (menú de
  pausa o cerrar la ventana) mientras sigue fallando abre un diálogo con Reintentar (en foco) y
  Salir sin guardar; Escape no lo cierra. Un `store()` fallido borra solo la copia que hizo.
  Ayuda de pruebas `FSR_LOCAL_SAVE_TEST` (`change=J:FOTOGRAMA:NOMBRE;read=A-B;write=A-B`, ver
  `src/fs_local.cpp`); el 2 dic 2026 se comprobó una sesión real con ella y con una causa real
  (una carpeta no vacía llamada `<save>.tmp`): reintento al desaparecer la causa, diálogo,
  Reintentar, Salir sin guardar. No comprobado con una persona, un mando físico, cuatro
  jugadores ni 16:9. `--slot` y Jugar escriben la recuperación antes de
  arrancar, porque el juego lee el archivo del disco. La pantalla de partidas
  muestra un aviso en inglés o español; el registro de la sesión local lo anota.
* Una GBA que devuelve en una fusión una partida con suma 0 (escritura del propio
  juego) se recupera igual (solo con prueba unitaria).

*Límite:* la cabecera de A Link to the Past de una partida ya descartada **no** se
restaura. Una partida nueva creada sobre una borrada también deja datos antiguos
bajo `INIT`, así que no se puede saber si esa parte estaba en uso. Sus datos quedan
byte por byte. Una partida recuperada antes de que el juego la arranque conserva
esa parte intacta.

**Comprobado (1 dic 2026, Windows).** Compilación; nueve pruebas `fs_`, con
`fs_save` cubriendo `Dos` creado y renombrado en cada ranura y en la partida 4, los
dos estados afectados, la copia conservada, la fusión, una partida borrada y todos
los nombres de dos caracteres de la cuadrícula. Sobre copias, launcher oculto, con
clics: `Dos` creada en las cuatro partidas; las cuatro renombradas a `D` y de nuevo
a `Dos`; el aviso de recuperación a 800×600 en los dos idiomas sin ninguna
escritura; un renombrado en un guardado afectado escribió la recuperación y
conservó el guardado anterior. El juego: una sesión de cuatro jugadores con las
cuatro partidas `Dos` dejó idénticos los dos `.sav`; con `--slot --bios-skip-intro`
por TCP, el bloque de sistema y la cabecera cargada contenían `Dos` en las partidas
1–3 y en la 4. Control: la compilación anterior sobre un guardado afectado cargó un
nombre vacío y marcó la partida `INIT`; la nueva cargó `Dos` desde ese guardado
descartado. Las sesiones locales sobre los dos estados afectados arrancaron y no
escribieron nada. Desde el launcher, Multijugador local → partida 4 e invitado →
Empezar, hasta el lobby y B dos veces para volver: los dos `.sav` sin cambiar ni un
byte. Evidencia: `local/prueba-dos/` (no está en el repositorio).

**Sin comprobar:** el juego escribiendo progreso en una partida **recuperada** (la
prueba del responsable, abajo, lo escribió en una **ajustada**); un mando físico en
una sesión así, aparte de la del responsable; otro emulador o el hardware leyendo
una partida así; Linux. Sin revisión independiente.

**Prueba del responsable con la partida 4 (1 dic 2026).** El responsable comunicó
que **el progreso de P1 se conservó al cerrar y reabrir, y que el invitado no
guardó**, como esperaba. Copia `local/prueba-dos/jugar/` (fuera del repositorio):
compilación `385e6533…`, los ajustes del responsable, las partidas 1 `A`, 2 y 3
`Dos` en el `.sav` y la 4 `Dos` en `.file4.sav`, todo iniciado desde el launcher
(Multijugador local). Leído de sus ocho sesiones y de los archivos, 1 dic 2026:

* **La primera escritura real de progreso vista en este proyecto.** Sesión
  `22-47-44` (partida 4 e invitado, dos mandos Xbox 360, teclado a nadie, 55.525
  fotogramas, unos 15 minutos): fase 3, plantas 0 a 3 (modo 2, luego modo 7 y luego
  modo 5), `player 1 saved file 4` entre los fotogramas 53.400 y 54.000, y ambos
  jugadores en el modo 2, fase 4 en el fotograma 54.600; salida por el menú de
  pausa en el 55.525. El registro encaja con una fase terminada y la siguiente
  empezada; el informe no dice qué fase.
* Reabierta dos veces (`23-03-26`, 2.909 fotogramas; `23-07-19`, 1.713; partida 4 e
  invitado): sala (modo 9) y, en la segunda, modo 5 en el fotograma 1.200; sin
  escritura; salida por el menú de pausa cada vez. La copia inicial de esas
  sesiones es el archivo guardado.
* **Archivos.** El `.sav` principal (partidas 1–3) es byte por byte el inicial
  (`efa17c68…`). La partida 4 cambió (`b95eac53…` a `83369e83…`): la suma de la
  cabecera de `0x0100` a `0xC90C` y seis tramos de bytes de los datos de la partida
  (`+0x05–06`, `+0x10–11`, `+0x14–15`, `+0x18`, `+0x1C–1D`, `+0x20–21` de su
  cabecera de 0x40), iguales en los dos espejos; el nombre, la parte de A Link to
  the Past y el bloque de sistema no cambiaron. **El juego conservó el byte
  `+0x0F` = `0x01`** (el byte libre del arreglo) en su propia escritura, en esa
  única escritura. No se creó ningún `.before-repair.sav` (no hizo falta recuperar
  nada).
* El invitado (P2) no guardó nada y las partidas 1–3 no se jugaron: la sesión
  anterior `14-57-48`, iniciada con las partidas 1 y 2 por defecto (el jugador no
  las había cambiado), jugó 8.095 fotogramas en la fase 4, planta 1 y salió por el
  menú de pausa sin guardar y con el `.sav` sin cambios.
* No comunicado: el **sonido** (el volumen de la copia termina en 20; no se dice
  si se oyó), qué fase se terminó y qué mostraba la selección de fase al reabrir.
  Los nombres del mando en Windows alternaron entre sesiones (P1 fue
  `Controller (XBOX 360 For Windows)` o `Xbox 360 Controller`); funcionaron ambos.

### 8.2 Sin BIOS para el usuario ✅ (BIOS de sustitución, 30 nov 2026)

**Prioridad del responsable (30 nov 2026):** la alfa debe permitir el
multijugador local solo con la ROM del jugador; lo demás queda en pausa hasta
lograrlo.

**Por qué la compilación pedía una BIOS.** El motor enlaza el código recompilado
de la BIOS original del desarrollador y además carga la imagen de 16 KB al
ejecutarse (lecturas de datos, comprobación SHA-1); el perfil GBA del launcher
exige ese archivo, y el juego local usa la ruta de arranque de netplay, que solo
aceptaba la imagen original. Así que ese ejecutable también contenía código
recompilado de la BIOS de Nintendo. *Use OpenBIOS* en el diálogo del launcher no
aporta nada para GBA (el diálogo está escrito para otra consola): borra la ruta
elegida.

**Qué ofrecía el motor y por qué no se usó.** En la revisión fijada, el HLE
opcional cubre las llamadas de cálculo, copia y descompresión y un salto del
arranque; `IntrWait` (`0x04`), `VBlankIntrWait` (`0x05`) y el vector de IRQ
(`0x18`) siguen ejecutándose en la BIOS recompilada. Upstream añadió proveedores
nativos para ellos (commits `0d03fb7`, `e131b61`, `d4ff64d`, 24 nov 2026, 264
commits por delante de la revisión fijada), pero se desactivan durante las
sesiones enlazadas (`native_service_window_allowed()` en el
`runtime_bus_bridge.cpp` de upstream; leído en el código, no compilado), y el
multijugador local es una sesión enlazada. Este cartucho llama a `0x00`, `0x01`,
`0x03`, `0x04`, `0x05`, `0x06`, `0x08`, `0x0B`, `0x0C`, `0x0F`, `0x11`, `0x12` y
`0x19` (los puntos de llamada de `generated/`; las llamadas desde código copiado a
RAM no aparecerían).

**Solución.** Una BIOS de sustitución con licencia libre,
[Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS) (MIT, en
`third_party/cultofgba_bios/` con su [procedencia](../third_party/cultofgba_bios/PROVENANCE.md)),
recompilada igual que la original, de modo que CPU, interrupciones y sesiones
enlazadas funcionan como antes.

* `tools/regen_bios.ps1` / `.sh` escribe `generated_bios_open/` (no se sube).
  `recompile.toml` nombra las entradas que el buscador no encuentra: el retorno del
  manejador de interrupciones (`0x120`) y los cuatro bucles de `CpuSet`
  (`0x268`–`0x2B0`).
* `-DFSR_FREE_BIOS=ON` (por defecto) enlaza ese código, incorpora la imagen al
  ejecutable (`src/fs_bios.*`) y copia la licencia en `licenses/` junto a él.
  `OFF` es la compilación de referencia con la BIOS original del desarrollador.
* Parche de motor `0008`: con una imagen incorporada no se pide, lee ni recuerda
  ningún archivo de BIOS (`--bios`, `[bios].path`, `bios.cfg`), el launcher no
  tiene fila de BIOS y la ruta de arranque acepta la imagen.
* El registro de sesión nombra la BIOS y su SHA-1.
* Al empezar se ve la pantalla de arranque de upstream (`CULT-GBA`, con los nombres
  de sus autores).

**Comprobado (30 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`).**

* Compilación; las ocho pruebas `fs_`; los parches 0001–0008 sobre fuentes fijadas
  limpias dan los archivos en uso. El ejecutable lleva el código y la imagen de la
  sustituta, y no aparecen los nombres de función propios de la original que se
  buscaron.
* Sonda, invitados: las entradas grabadas esta mañana llegaron a una fase con dos
  GBA; después P1 y P2 se movieron por turnos y las dos imágenes coincidieron.
  Recorridos con guion de 2, 3 y 4 jugadores, 18.000 fotogramas cada uno,
  terminaron en la fase sin ninguna entrada nativa ausente. A+B+Select+Start en P1
  dentro de una fase volvió a las pantallas de la historia.
* Una carpeta limpia fuera del proyecto (ejecutable, `assets/`, `licenses/`; sin
  BIOS, `.cfg`, `.ini` ni `game.toml`), launcher oculto y con guion, el diálogo de
  archivos respondido por gdb, mandos físicos ocultos, sin audio: juego local →
  Game files (*Choose your game ROM first*, sin fila de BIOS) → ROM → juego local →
  Start. Una ventana visible, alimentada por `FSR_LOCAL_INPUTS`, llegó a una fase
  (modo 2, fase 4) en el fotograma 1800; entre los fotogramas 3000 y 3600 la cámara
  de P1 pasó de 355,739 a 316,747 y la de P2 de 400,744 a 447,747; la imagen de la
  ventana los muestra separados. Un registro de todos los archivos abiertos no
  muestra ninguna imagen de BIOS: el único nombre con *bios* es `bios.cfg` en esa
  carpeta, que no existe.
* Al reabrirla se recuerda la ROM y el juego local abre. Una segunda carpeta con el
  `game.toml` del repositorio y un `bios.cfg` que nombra un archivo basura también
  abre el juego local, nunca abre ese archivo y no tiene fila de BIOS (no se pulsó
  Start).

**Sin comprobar:** una persona jugando con teclado o mandos reales; el **sonido**
(todas las ejecuciones fueron mudas; en la sustituta están vacías `SoundBias`, la
única llamada de sonido de la lista anterior, y también `SoundDriverMode`,
`SoundDriverMain`, `SoundChannelClear` y otras, mientras que `SoundDriverInit`,
las llamadas de VSync y `MidiKey2Freq` tienen código; corregido el 30 nov 2026,
aquí decía que todas las del controlador de sonido estaban vacías); una
comparación fotograma a fotograma con la BIOS original; jefes, una fase terminada,
el juego escribiendo su guardado, 16:9 y el menú de pausa en esta compilación; que
`bios.bin` corresponda a sus fuentes (no se recompiló); una compilación en Linux;
la compilación `OFF`; un equipo sin MSYS2. Sin revisión independiente.

**Aceptación del responsable (30 nov 2026).** El responsable da por cumplido el
objetivo, jugar en local aportando solo la ROM, y hasta ahora no ha notado
fallos; el aviso no dice qué se probó. **Comprobaciones pendientes de esta
compilación:** el sonido, terminar una fase y que el juego guarde.

**Distribución (responsable, 30 nov 2026).** Conservar `licenses/` junto al
ejecutable. Excluir el ejecutable antiguo de referencia
(`local/prueba-sinbios/referencia/`), que lleva código recompilado de la BIOS de
Nintendo, y cualquier compilación con `FSR_FREE_BIOS=OFF`. No hay un script de
empaquetado, así que nada lo impone.

**Procedencia de las imágenes del launcher y contenido del ejecutable (2 dic 2026;
comprobación de solo lectura, nada ejecutado; a petición del responsable, para decidir
cómo distribuir la alfa).** *Imágenes,* recomp-ui en `7c635c6`
(`coverage-20261018-13-g7c635c6`). Los archivos de `assets/` no están modificados en el
árbol de trabajo, y las copias del candidato 2 son idénticas byte a byte (SHA-256
comparado). La `LICENSE` de recomp-ui es MIT, Copyright (c) 2026 Matthew Stanley; su
`assets/common/img/NOTICE.md` cubre solo `flags.png`.

| Archivo | Fuente de la atribución | Estado |
|---|---|---|
| `brand_mark.tga` (496x355) | Añadido en `9458157` (Matthew Stanley, 16 jul 2026), «extraído del launcher_ng de snesrecomp». No se registra autor ni licencia. Se acredita a recomp-ui (MIT) solo porque el repositorio es MIT. | **Sin confirmar:** quién lo hizo y con qué licencia, antes de venir de snesrecomp |
| `verdict_ok/warn/bad/none.tga` (100x100) | Añadidos en `3a4943d`; el `docs/HANDOFF.md` de recomp-ui dice que las imágenes de PSX se convirtieron de `psxrecomp/runtime/launcher/assets/img`. Otro repositorio, no examinado. Mismo crédito MIT. | **Sin confirmar:** origen y licencia en psxrecomp |
| `pad_gba.tga` (320x209, RGBA) | Mensaje de `78cac4a`: «la foto transparente del AGB-001 de Wikimedia Commons (Evan-Amos / Vanamo Online Game Museum, dominio público)». La única fuente es ese mensaje; no se miró la página de Commons y el archivo no guarda metadatos. | **Declarado, no verificado.** No evaluado: que muestra un producto de Nintendo (marca, asunto aparte) |

Los créditos de esos commits de recomp-ui nombran a una IA como coautora; no dicen
quién hizo los píxeles. El texto de créditos del candidato 2 (`ASSETS-ATTRIBUTION.txt`)
ya dice que el crédito MIT no está confirmado; no se ha cambiado.

*Enlazado en el ejecutable.* `CMakeLists.txt` toma todos los `.c`/`.cpp` de `generated/`
(36 archivos, unos 429 MB, hechos en local desde la ROM del jugador con `gba_recompile`:
32 trozos `recompiled_NNN.cpp`, `dispatch_table.cpp`, `symbol_map.cpp`, `recompiled.h` y
un README) en `fsr_game` y los enlaza en `FourSwordsRecomp.exe`. En el ejecutable del
candidato 2 (111.331.066 bytes) `.text` ocupa 90.618.000 bytes y `.rdata` 13.975.008: el
código del cartucho traducido es la mayor parte del archivo. `generated_bios_open/`
(776 KB) es la BIOS de **sustitución** recompilada, y
`third_party/cultofgba_bios/bios.bin` (SHA-1 `756f7e25…`) va incrustada como bytes; las
dos son MIT (Cult of GBA), no de Nintendo. La BIOS original solo se enlaza con
`FSR_FREE_BIOS=OFF`, que no se distribuye. *No comprobado:* si el código generado lleva
además datos de la ROM (tablas, constantes) aparte de las instrucciones traducidas: exige
leer `generated/` o la ROM, y no se hizo. Las imágenes de los jugadores se leen de la ROM
en ejecución (intención del diseño, ver `THIRD-PARTY.txt`; no se ha vuelto a comprobar).

**Discrepancia, abierta:** la sección 0 y `README.md` dicen que no se incluye ni se
distribuirá código generado, pero un ejecutable distribuido lo lleva compilado. Las dos
afirmaciones se mantienen hasta que el responsable decida cómo distribuir (sin decidir;
aquí no se da opinión legal). Para el paquete de la opción B (3 dic 2026) la afirmación se cumple en el propio ZIP: véase
la última sección de este documento. Opciones vistas: no distribuir el ejecutable y dar fuente
más pasos de compilación; distribuirlo tras decidir sobre esos archivos; o un paquete en
el que el jugador genere el código. Las rutas incrustadas de las dos carpetas de
compilación en el ejecutable son un punto menor aparte (el multijugador local no las usa,
2 dic 2026).

**Límites.** El ejecutor en línea sigue exigiendo la imagen original, así que el
juego en línea (cerrado en la alfa) no funciona en la compilación por defecto, y
la identidad de compilación de netplay no abarca la BIOS.

El plan anterior, servicios nativos sin ningún código de BIOS, **no está hecho** y
sigue como opción; upstream ha hecho parte. Texto del plan:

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

**Controles de tamaño de imagen y proporción (27 nov 2026).** Las dos casillas
de la página Local son ahora dos desplegables: **Image size** (*Fit to
available space*, el de por defecto, o *Whole-number scale (advanced)*) y
**Aspect ratio** (*3:2 (original)*, el de por defecto, o *16:9
(experimental)*). La página indica además que el color y la pantalla completa
se configuran en los Settings del launcher. Solo cambian los controles: los
mismos dos campos del plan, las mismas claves y valores del archivo, así que
las opciones guardadas no necesitan conversión, y el renderizado no cambia.

* Comprobado (27 nov 2026; Windows, `FSR_LOCAL_IRIS=OFF`): la compilación y los
  tests `fs_prefs`, `fs_layout` y `fs_pads`. Un arnés temporal (fuera del
  repositorio) compiló `src/fs_slots_ui.cpp`, lo dibujó en una ventana oculta e
  inyectó clics de ratón, sobre archivos de ajustes de prueba: sin archivo la
  página mostró Fit y 3:2; las dos entradas de los dos desplegables cambiaron
  el plan; Start las guardó y una ejecución nueva las cargó; un cambio seguido
  de Back dejó el archivo como estaba; Start sobre una copia sin cambios de un
  archivo existente lo reescribió byte a byte. Dos ejecuciones `--local` de 120
  frames con una copia del ejecutable, cuatro invitados forzados a 1920×1080:
  `fit` con `3:2` dibujó vistas de 809×539 e `integer` con `16:9`, de 852×480.
* Distribución: la primera versión no cabía en la ventana por defecto de la
  pantalla (880×640) con cuatro jugadores en 16:9 (Start y Back quedaban
  cortados). Con menos separación, el aviso de 16:9 en una línea y la nota de
  Settings junto a los botones cabe, también en el mínimo de 800×600. A 800
  píxeles de ancho se corta el borde derecho de las etiquetas **Keyboard**;
  este trabajo no cambió las filas de jugadores.
* Sin comprobar: el recorrido con clics desde el launcher hasta la partida con
  el ejecutable real (el arnés repite el guardado que `src/main.cpp` hace al
  pulsar Start) y la página con mandos conectados.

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
* **Entera** (`--local-scale integer`, o **Image size** en la página Local):
  todos los píxeles del mismo tamaño, con bandas más grandes.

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
   repetirla. Hay 4 partidas desde el 1 dic 2026 (antes 3; la 4 en su propio
   `.sav`, sección 8.1); quien no tiene una juega como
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
multijugador local la ofrece como opción (`--local-view 16:9`, o **Aspect
ratio** en la página Local), comprobada en el tutorial y en los tres pisos de
las otras cuatro fases, salas de jefe incluidas; 3:2 sigue siendo el valor por
defecto.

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

**El prototipo del iris no forma parte de esta versión.** Un experimento que prolongaba el
iris a los márgenes (26 nov 2026) existe solo en el árbol de trabajo del responsable: necesita
un parche del motor sin publicar (0004) y un módulo que reproduce una rutina del juego, así
que ninguno de los dos está en un commit. Sus notas, mediciones y limitaciones no están en
este documento; esta versión abre los márgenes fila a fila, como se describe arriba. Donde
una comprobación de abajo dice `FSR_LOCAL_IRIS=OFF`, se refiere a esa opción local de
compilación, que esta versión no tiene. Los tiempos que mencionan el prototipo se tomaron con
él presente.

*Compilación sin netplay* (`-DGBARECOMP_NETPLAY=OFF`, 26 nov 2026, con el módulo
local del iris desactivado). **No** compila tal cual: una línea de `src/main.cpp` usa el tipo de
lanzamiento de netplay (compilar ese archivo de `2d400d3` falla igual) y
`FourSwordsLinkProbe` no enlaza (usa la vista ancha sin condición, como en
`2d400d3`; la sonda de ese commit se leyó, no se enlazó). Protegiendo esa línea en una copia
temporal, todo lo demás del juego compiló y enlazó, pasaron sus cinco pruebas
`fs_` y una ejecución de dos jugadores volvió a 3:2 como está previsto. Aquí no se
ha arreglado.

## 12. Rediseño del launcher «Sala», fase 1 (28 nov 2026)

Referencia visual: la maqueta del responsable (`local/design-review/Sala.png`,
fuera del repositorio): navegación superior, tarjetas grandes, colores planos y
un foco lavanda visible.

Este texto describe las páginas con todas las formas de jugar disponibles; lo
que cierra la beta de multijugador local está al final de la sección.

**Una sola ventana.** Inicio (**Un jugador**, llamada **Jugar** antes de la beta;
**Multijugador local**; **Netplay**),
**Ajustes**, la pantalla de partidas y la página Local se dibujan en la propia
ventana del launcher recomp-ui, que se puede reducir hasta 800×600. La cabecera
lleva a Jugar, Ajustes, Controles, Archivos del juego y Mods.

* **Un jugador** muestra los tres archivos del cartucho (sección 8.1) y arranca el
  elegido con las comprobaciones del propio PLAY del launcher (aviso de BIOS,
  parche de ROM, mods). **Multijugador local** abre la página Local (sección 10)
  como diálogo sobre Inicio y, en la beta, tiene el foco al abrir el launcher.
  **Netplay** abre las páginas netplay originales del
  launcher, que conservan su propia cabecera. Sin ROM y BIOS válidas, Jugar y
  Multijugador local llevan a Archivos del juego. La pestaña de la cabecera
  sigue llamándose Jugar.
* **Ajustes** contiene Modo de pantalla, Tamaño de ventana, Modelo de pantalla
  (*Colores directos (Raw)* para `raw`), Filtrado lineal y un enlace a
  Multijugador local; debajo, Volumen y, en *Launcher*, el tema, el idioma y
  *Saltar el launcher al iniciar*. Los ajustes del juego son los mismos valores
  de `config.ini` y se guardan como antes: al empezar una partida. La pantalla
  completa exclusiva **no** se convierte; la fila avisa de que el juego local la
  abre sin bordes.
* **Controles**, **Archivos del juego** (ROM, partida, BIOS) y **Mods** muestran
  los paneles originales.
* El **tema** (oscuro, claro) y el **idioma** (inglés, español) se aplican al
  momento y se guardan en `fsr_launcher_ui.ini` junto al ejecutable
  (`src/fs_ui_prefs.*`). El español cubre la cabecera, Inicio, Ajustes, las
  partidas, la página Local y sus diálogos. Controles, Mods, Netplay, el
  contenido de los paneles de Archivos del juego, los diálogos del launcher
  original y los errores de guardado siguen en inglés.
* Si se salta el launcher, la pantalla de partidas se sigue abriendo en su
  ventana, como antes, con sus colores oscuros de siempre (el idioma guardado
  sí se aplica). Con `--slot`, Un jugador arranca ese archivo y Multijugador
  local queda desactivado.

**Cómo está hecho.** `patches/recomp-ui/0001-launcher-host-ui.patch` añade
ganchos opcionales para el juego (tema, fuentes, estilo, cabecera, cuerpo, pie)
y expone la acción del botón PLAY; un juego que no registre nada conserva el
launcher original. Las páginas son `src/fs_sala.cpp`; `src/main.cpp` toma de
ellas la elección del jugador en lugar de abrir la pantalla de partidas.

**Teclado y mando.** La navegación direccional de Dear ImGui solo considera un
nivel de ventanas hijas aplanadas mientras la ventana del launcher tenga un
candidato propio: una página dentro de una hija anidada se saltaba a favor del
Volver del pie. Por eso las páginas se dibujan directamente en el cuerpo del
launcher, el pie es una ventana propia y en estas páginas los paneles originales
están aplanados. Escape o el botón B retroceden un paso; una lista o un diálogo
reciben antes esa pulsación y devuelven el foco al control de origen. El diálogo
de borrado empieza ahora en **Cancelar**.

**Comprobado (28 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)**, ejecutando una
copia del ejecutable sobre copias de los ajustes y de la partida, en una ventana
oculta del launcher manejada con `LNG_SCRIPT` (eventos de ratón y teclado
inyectados y un mando **virtual**):

* compilación sin avisos; las seis pruebas `fs_`;
* Inicio → Ajustes → tema e idioma → Inicio, y después 800×600 y 1920×1080, con
  teclado, con ratón (tema, idioma, pestañas) y con el mando virtual (tema e
  idioma); las dos opciones sobrevivieron a un reinicio;
* capturas de Inicio y Ajustes en oscuro/inglés y claro/español a ambos tamaños;
* la página Local y los diálogos de nombre, borrado y salto caben en 800×600; el
  foco volvió a la tarjeta, botón o fila de origen; confirmar dos veces en
  Borrar dejó la partida sin cambios;
* las flechas recorrieron todos los controles de Ajustes y los de Archivos del
  juego y Controles hasta el pie; la tarjeta Netplay llegó a la página de modo
  netplay;
* de las páginas a una partida, en dos ejecuciones cortas en ventana y sin
  sonido: un tamaño 2× puesto en Ajustes y el primer archivo abrieron una ventana
  de 480×320 y escribieron `config.ini`; Multijugador local con la proporción
  cambiada a 3:2 la guardó y arrancó cuatro jugadores con el archivo 1 y tres
  invitados;
* la pantalla de partidas independiente, dibujada con un arnés temporal;
* los ajustes y la partida del responsable no cambiaron.

**Sin comprobar:** un mando físico; el launcher en una ventana visible manejado
por una persona; escalas DPI distintas de la del equipo de desarrollo; entrar en
una sala netplay; los avisos de BIOS distinta y de primera configuración;
instalar un mod; capturar una asignación nueva en Controles; el número de archivo
dentro de la partida de un jugador; volver de una partida al launcher.

**Revisión independiente (28 nov 2026, `fsr-reviewer`, por lectura del
código).** Cuatro fallos que los primeros recorridos no cubrían, corregidos el
mismo día: el foco saltaba a la cabecera o a Volver al cerrar una lista en una
página original (se quitó la restauración de foco propia; la de Dear ImGui lo
devuelve); la página Local podía empezar con un guardado ilegible, lo que cerraba
el programa (Start queda desactivado y explica por qué); B o Escape al ajustar el
volumen salían además de Ajustes; y la pulsación que termina la captura de una
asignación salía además de la página. También encontró las páginas netplay
aplanadas en contra de la propia descripción del parche (corregido). Vuelto a
comprobar con guion: el retorno de foco de la lista y de Renombrar, el guardado
ilegible, B sobre el volumen, Escape al cancelar la captura de una tecla, los
recorridos principales, un arranque local y las capturas. El caso de capturar un
botón del mando no se reprodujo: en esta compilación la página de asignaciones de
GBA solo captura teclas.

**Queda para la fase 2:** las filas y los sprites de la página Local (hecho: véase
**Página de Multijugador local** más abajo, que además sustituye al diálogo
descrito arriba y en la beta).

### Beta de multijugador local (28 nov 2026)

Decisión del responsable: preparar el launcher para una beta centrada en el
multijugador local. El rediseño de Controles, los sprites y el menú de Esc son
bloques aparte.

**Interruptores.** `src/fs_modes.h`: `kSinglePlayerOffered` y `kOnlineOffered`,
ambos a `false`. Un jugador y netplay siguen compilados y conectados; ponerlos a
`true` está pensado para recuperarlos (no se ha compilado así).

**Lo que ve el jugador.**

* Inicio conserva las tres tarjetas. **Un jugador** y **Netplay** están
  desactivadas y llevan **Muy pronto** (*Coming Soon*); **Multijugador local** es
  la única opción y tiene el foco inicial.
* Una página de netplay, la pida quien la pida, vuelve a Inicio.
* El diálogo Local tiene un botón **Partidas** (*Save files*): las partidas solo
  se podían crear desde la tarjeta de un jugador. Abre la página de partidas para
  crear, renombrar y borrar, sin Jugar; Volver o Escape regresan al diálogo.
* **Ajustes:** *Saltar el launcher al iniciar* está desactivado y su valor
  guardado se conserva; la fila de Filtrado lineal indica que solo se aplica a un
  jugador y online (muy pronto).
* Una ejecución interactiva sin `--slot` muestra siempre el launcher, también con
  `skip_launcher = 1` en `config.ini`, así que una configuración anterior sigue
  llegando a Multijugador local.
* La pantalla de partidas independiente (no se pudo mostrar el launcher) no
  ofrece Jugar, y su botón Online está desactivado con *Muy pronto*.
* La línea de comandos no se restringe: `--slot` (esa partida en un jugador,
  Multijugador local desactivado, el launcher saltado si así está configurado),
  `--no-launcher`, `GBARECOMP_NO_LAUNCHER=1`, `--rom` y las opciones de netplay
  conservan sus caminos.

**Comprobado (28 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)**, del mismo modo que
arriba, sobre copias de los ajustes y de la partida:

* compilación sin avisos; las seis pruebas `fs_`;
* ratón: pulsar las dos tarjetas cerradas no hace nada; Multijugador local abre;
* las vistas de netplay forzadas por guion terminaron en Inicio;
* teclado: izquierda y derecha se quedan en Multijugador local, Intro lo abre,
  Escape devuelve el foco a la tarjeta, arriba y abajo van entre las pestañas y
  la tarjeta;
* mando virtual: lo mismo con la cruceta, A y B, y Multijugador local → Partidas →
  B → diálogo → B → Inicio. Los mandos físicos se ocultaron al proceso: había uno
  conectado y el launcher escucha al primero;
* una partida creada desde Partidas con el ratón en la partida de prueba, que el
  diálogo ofreció después a un jugador;
* `skip_launcher = 1`: el launcher apareció igualmente y, tras un arranque local
  real (corto, en ventana y sin sonido), el valor seguía en 1;
* las filas desactivadas de Ajustes; `--slot 1` (Un jugador activo, Multijugador
  local desactivado); el diálogo Local con cuatro jugadores y 16:9 a 800×600 en
  claro y español; la pantalla de partidas independiente en un arnés temporal;
* Inicio en oscuro/inglés y claro/español a 800×600 y 1920×1080;
* estas ejecuciones no cambiaron los ajustes ni las partidas del responsable.

**Sin comprobar:** un mando físico en la compilación beta; el programa recurriendo
a la pantalla de partidas independiente; `--no-launcher`, la variable de entorno
y las opciones de netplay; una compilación con los interruptores activados.

**Revisión independiente (28 nov 2026, `fsr-reviewer`, solo por lectura del
código; sin compilar ni ejecutar).** Ningún fallo crítico, alto ni medio. Se
detuvo una vez en su límite de turnos e informó en una única continuación, con
cobertura parcial: los paneles originales y Mods no se leyeron enteros, así que
que netplay solo arranque desde sus páginas es una deducción; el foco y un mando
físico no se juzgaron ejecutando; la lista *Comprobado* de arriba no se
verificó, ni PLAYTEST más allá de su línea sobre crear una partida. Las
regresiones de la página Local y de las partidas, y los interruptores activados
(sin leer el propio `fs_slots_ui.h`), no dieron nada.

* Bajo, corregido el mismo día (abajo): en la pantalla de partidas independiente
  (el recurso) nada daba el foco inicial a **Multijugador**.
* Bajo, anterior a la beta, corregido el mismo día (abajo): esa pantalla solo
  recibía la ROM de `--rom`, que el recurso no añade, así que sin un `.sav` no
  podía crear la primera partida.
* Señalado como posible camino a netplay y descartado por lectura: con
  `RECOMP_NETPLAY_LAUNCH` definida, el host netplay de GBA no ofrece
  `ingest_launch`, así que el launcher rechaza el registro y se cierra.

**Correcciones de esos dos (28 nov 2026).** Mientras Un jugador esté cerrado,
**Multijugador** toma el primer foco de la pantalla independiente. Cuando no hay
`.sav`, `src/main.cpp` busca la ROM antes de abrir esa pantalla como lo hace
`run_game()` (`rom.cfg` y, si no, un diálogo de archivo), y solo acepta el volcado
admitido, porque la partida nueva se construye a partir de él. Con un `.sav` no
se busca nada.

* Comprobado: compilación sin avisos; las seis pruebas `fs_`; en un arnés
  temporal que dibuja la pantalla real en una ventana oculta, con teclas y
  botones de mando inyectados, el foco inicial, abrir y cerrar Multijugador, ir a
  las filas y volver, y una primera partida creada con el ratón (8192 bytes); los
  mismos pasos sin ruta de ROM no crean nada. En el programa, con el launcher
  forzado a declararse «no disponible» desde un depurador, la pantalla recibió la
  ruta de `rom.cfg` cuando no había `.sav` y ninguna cuando lo había; la
  ejecución se detuvo antes de abrir la ventana. Los ajustes y las partidas del
  responsable no cambiaron.
* Sin comprobar: la pantalla independiente vista y usada dentro del programa; el
  diálogo de archivo (sin `rom.cfg`, o con uno que nombre otro archivo); un mando
  físico. Si se cancela el diálogo, crear una partida sigue fallando con «ROM too
  small». Estas correcciones no tienen revisión independiente.

**Prueba del responsable (28 nov 2026)**, ventana visible sobre una copia de
prueba y con un mando físico de Xbox 360: comunicó que los seis pasos pedidos
funcionaron (foco inicial de Inicio y las dos tarjetas cerradas; ir a las
pestañas y volver; abrir y cerrar Multijugador local con el foco de vuelta en la
tarjeta; Partidas y volver; empezar una partida con al menos dos jugadores; **B**
dos veces en la pantalla de enlace de vuelta al launcher). El botón **Partidas**
queda aprobado. Nota: esa copia de prueba no guarda registro de ninguna sesión
local iniciada y su archivo de ajustes de Local no se reescribió, así que los dos
últimos pasos constan por el informe del responsable, sin corroboración en esa
copia.

**Primer inicio sin guardado (28 nov 2026)**, con guion sobre una copia sin
`.sav` ni archivo de ajustes de Local, launcher oculto, ratón inyectado y un
mando virtual: Multijugador local → tres jugadores, teclado en el jugador 3, sin
mando para el jugador 2 → Partidas → una partida creada con el mando y el ratón →
B → el diálogo con los mismos jugadores y dispositivos y la partida nueva ya en
el jugador 1 → pasada al jugador 3 → Start. La sesión arrancó (ventana sin
sonido) con `files guest,guest,1, keyboard: player 3`, llegó al fotograma 1200 en
el lobby y guardó los ajustes; el `.sav` ocupaba 8192 bytes. El mando virtual no
existe en el proceso del juego, así que esa sesión no tenía mando. No se recorrió
el regreso desde ella. Volver desde Partidas conserva jugadores y dispositivos;
en esa compilación las partidas de cada jugador se asignaban otra vez desde la
primera en uso; corregido más tarde ese mismo día (abajo).

### Transiciones (28 nov 2026)

Petición del responsable: menús fluidos sobre lo ya implementado, minimalistas en
ambos temas. Controles, los sprites y el menú de Esc siguen siendo bloques aparte.

| Qué | Tiempo | Cómo |
|---|---|---|
| Anillo de foco | 120 ms | un solo anillo se desliza del control anterior al nuevo |
| Tarjetas y rellenos de pestaña | 120 ms | aparecen y se desvanecen |
| Cambio de página | 170 ms | la nueva aparece y sube 8 unidades; la cabecera se queda |
| Subrayado de pestaña | 170 ms | se desliza a la pestaña nueva |
| Apertura de diálogo | 170 ms | aparece y sube 10 unidades sobre la página atenuada |
| Cierre de diálogo | 150 ms | una copia de su último fotograma se desvanece y baja |

Los tiempos son tiempo real (`src/fs_tween.h`), no fotogramas, y no dependen del
juego, que no se ejecuta mientras el launcher está abierto. Todas frenan al
llegar.

**La entrada no espera** (`src/fs_motion.*`). El foco y las acciones son de Dear
ImGui y ocurren al momento; las transiciones solo cambian lo dibujado, después de
los controles. Un destino nuevo sustituye al que estaba en curso, así que nada se
acumula. La copia de un diálogo que se cierra no se puede pulsar ni enfocar, se
descarta si se abre otro, y el foco ya está de vuelta en quien lo abrió. Entre
dos diálogos o páginas el anillo no cruza la pantalla: aparece en su sitio nuevo.

**Arreglos de Volver.** Volver en Inicio sin nada que cerrar ya no quita la
selección (Dear ImGui la ocultaba y la siguiente confirmación no hacía nada; la
compilación anterior hacía lo mismo). Un segundo Volver mientras el diálogo Local
regresa desde Partidas cancela ahora ese regreso.

**Sin animar:** las listas desplegables, los avisos propios del launcher
original, la pantalla de partidas independiente; el relleno que Dear ImGui pone en
sus botones enfocados sigue cambiando al momento, bajo el anillo deslizante. En
Controles, Archivos del juego y Mods solo se aplican el anillo, la aparición de
página y las transiciones de los diálogos.

**Comprobado (28 nov 2026)** en el launcher real, ventana oculta, copias de los
ajustes y de la partida, con teclas inyectadas y un mando virtual: compilación sin
avisos; las siete pruebas `fs_` (`fs_tween`: mismo resultado con cualquier ritmo
de fotogramas, sin pasarse, cambio de destino sin saltos ni cola); capturas de
fotogramas intermedios y finales del anillo, de una página y de los diálogos
Local, de nombre y de borrado, en oscuro/inglés y en claro/español a 800×600;
flechas rápidas que terminan en la última elección; Volver justo después de abrir
el diálogo Local y justo después de abrir Ajustes; abrir, cerrar y reabrir con
pulsaciones consecutivas; dos Volver seguidos desde Partidas; el foco de vuelta en
la tarjeta, pestaña o botón que abrió cada cosa; la partida de prueba sin cambios.
Un clip de una ventana visible (pantalla de 143 Hz, capturado a unos 58
fotogramas por segundo) muestra el recorrido con el mando virtual:
`build/diag/sala-phase1/beta/motion/` (fuera del repositorio). Los ajustes y las
partidas del responsable no cambiaron.

**Sin comprobar:** un mando físico con las transiciones; su aspecto juzgado por
una persona; el uso con ratón más allá de los clics; escalas DPI distintas de la
del equipo de desarrollo; volver a capturar una asignación en Controles. Un Volver
pulsado mientras sigue apretado el botón de confirmar que abrió una página se
ignora (una guarda anterior). Sin revisión independiente.

**Prueba del responsable de las transiciones (28 nov 2026)**, mando físico de
Xbox 360: las páginas y los diálogos se sienten bien; el anillo de foco avanzaba
a pequeños saltos, como a pocos fotogramas por segundo. Los pasos 5 y 6
anteriores pueden quedar como informados y sin corroborar en aquella copia.

**Ritmo del anillo de foco (28 nov 2026).** Causa, medida con una traza temporal
en una ventana visible, en una pantalla de 143 Hz y con un mando virtual: el bucle
original del launcher espera hasta 16 ms un evento antes de cada fotograma y
después a la pantalla, así que un anillo en movimiento tenía un fotograma cada
unos 25 ms (mediana 24,8; 5,9 fotogramas por movimiento) y recorría cerca de la
mitad en el primer paso. Arreglo: mientras el anillo o un resaltado se mueven,
`src/fs_motion.cpp` envía un evento propio para que esa espera vuelva al momento;
duraciones, curva y entrada no cambian, y el motor tampoco. Después: mediana
8,6 ms (percentil 90 9,3; máximo 15,1), 14,4 fotogramas por movimiento, primer
paso de cerca de una quinta parte; el anillo no retrocedió en 19 movimientos, ni
antes ni después; la mediana de todos los fotogramas registrados siguió en 25 ms.
Sin espera a la pantalla (la ventana oculta de pruebas) esos fotogramas van tan
rápido como permita el equipo mientras el foco se mueve. El relleno que Dear ImGui
pone en un botón original enfocado sigue cambiando en el primer fotograma, antes
que el anillo: se conserva, es la respuesta inmediata a la pulsación. Evidencia:
`build/diag/sala-phase1/beta/motion/` (fuera del repositorio). Sin comprobar: un
mando físico tras el arreglo.

**Partidas conservadas al volver de Partidas (28 nov 2026).** Al volver de
Partidas (Volver o B) el diálogo Local conserva la partida de cada jugador.
Renombrar la mantiene en su jugador; borrar una asignada deja como invitado solo a
ese jugador, también si se crea otra en su hueco; la creada ahí no se asigna a
nadie. Abrir Multijugador local de nuevo (Inicio, Ajustes) sigue dando al jugador
N la N-ésima partida en uso. Comprobado con guion en el launcher real sobre una
copia de prueba con dos partidas: J1 invitado y J2 con partida, ir y volver;
renombrar la de J2; borrar la de J2 con J1 en la otra; borrar y crear en el mismo
hueco; una apertura nueva después.

### Mods cerrado en la beta (28 nov 2026)

El responsable aprobó el anillo de foco tal como quedó tras el arreglo de ritmo,
probado con el mando físico, y pidió cerrar también Mods.

`kModsOffered = false` (`src/fs_modes.h`). La pestaña **Mods** sigue; con ratón,
teclado o mando abre un aviso sobre la página que se ve (*Mods en desarrollo* /
*Mods in development*, **Entendido** / *Got it*) en el tema y el idioma elegidos,
con el foco en el botón. El botón, Escape y B lo cierran: la página se conserva y
el foco vuelve a quien lo abrió. Los saltos del launcher original a Mods (un
parche de ROM o un mod que no se puede preparar) se convierten en el mismo aviso
sobre la página en la que estaba el jugador. Las transiciones son las de los demás
diálogos. Los mods siguen compilados; la línea de comandos no se restringe. Esta
compilación no carga mods en el juego local (`runtime.cpp` los omite para el tipo
de lanzamiento que usa; leído, sin ejecutar).

* Comprobado con guion sobre una copia de prueba: ratón, teclado y mando virtual;
  cierre con el botón, Escape y B; el aviso sobre Inicio, Ajustes, Controles,
  Archivos del juego y Partidas, en oscuro/inglés y en claro/español a 800×600; un
  clic fuera lo deja abierto. El salto original se forzó desde un depurador en
  Ajustes. Compilación sin avisos, las siete pruebas `fs_`; los ajustes y las
  partidas del responsable sin cambios.
* Sin comprobar: un mando físico; un fallo real de parche o de mod; una
  compilación con el interruptor activado. Si un mod activado antes no se pudiera
  preparar, el jugador vería el aviso y no podría desactivarlo desde el launcher
  (en el equipo de desarrollo no hay ningún mod instalado). Sin revisión
  independiente.

### Controles (28 nov 2026)

Petición del responsable: sustituir la imagen de la Game Boy por un mapa del
dispositivo elegido, ayudas según el dispositivo en uso y botones de pestaña. Los
dibujos y la lista del teclado descritos aquí se sustituyeron ese mismo día:
véase la revisión visual más abajo.

**Qué se puede asignar.** Solo el teclado: `keybinds.ini` `[player1]`, que leen
un jugador y el jugador local que tenga el teclado. Los botones del mando son
fijos en el juego (`src/fs_pad_map.h`, la tabla que lee `src/fs_pads.cpp`); el
juego local mueve además con el stick izquierdo. La página lo dice y no ofrece
reasignar mandos.

**La página** (`src/fs_controls.*`, `src/fs_sala.cpp`). Elección entre Teclado,
Xbox, Switch Pro y PlayStation, que se conserva mientras el launcher esté abierto
y solo cambia el jugador, navegue con lo que navegue. Dibujado, sin imágenes.

* Teclado: las teclas usadas van rellenas y con nombre, con las letras de la
  distribución del jugador; las acciones en teclas fuera del dibujo o sin tecla se
  listan. Debajo, un botón por acción captura una tecla nueva con la captura
  original (Esc cancela, Retroceso la quita). **Más opciones del teclado** abre la
  página original (asignar todas seguidas, restablecer).
* Mandos: el mando con cada botón usado, su nombre impreso y la acción de GBA. En
  el juego SDL nombra los botones frontales de Nintendo por su letra (el ajuste
  «por posición» del launcher se borra al cerrarse: comprobado con una sonda), así
  que en un Switch Pro A es el botón derecho; los menús del launcher confirman con
  B, el de abajo.
* Los atajos del teclado (`config.ini` `[KeyMap]`) se dibujan ahora en la propia
  página: como panel aparte quedaban bajo el borde y las flechas y la cruceta los
  saltaban hacia Volver.

**Ayudas.** El pie de cada página muestra Mover, Confirmar, Volver y Pestañas
según el dispositivo de la última entrada (una tecla o un clic: teclado; un botón
o stick: su familia según el tipo que informa SDL; los mandos desconocidos como
Xbox). La nota de Ajustes sobre el guardado pasó bajo su título.

**Botones de pestaña.** LB/RB, L/R, L1/R1, y **Q/E** en el teclado (añadidas aquí
para que el teclado tenga una tecla de pestaña que mostrar). No dan la vuelta;
Mods muestra su aviso. Una pulsación con un diálogo o una lista abiertos,
mientras se ajusta un control o se asigna una entrada, se queda ahí, también
después de terminar hasta que se suelte el botón.

**Comprobado (28 nov 2026)** con guion sobre copias de prueba, ventana oculta,
teclas inyectadas y mandos virtuales con los identificadores USB de Xbox One,
familia PS5 y Switch Pro (gancho de prueba `pad:attach:<vid>/<pid>`):
compilación sin avisos, las siete pruebas `fs_`; capturas de los cuatro mapas con
sus ayudas en español oscuro y claro y en inglés oscuro; reasignar, cancelar y
quitar una tecla cambiando solo esas líneas de `keybinds.ini`, con `[player2]`
intacto; un atajo capturado en `config.ini`; los botones de pestaña a través de
las pestañas, en los dos extremos, sobre el aviso de Mods y el diálogo Local, con
una lista abierta, ajustando el volumen y durante una captura; el mapa elegido
conservado al navegar con otro dispositivo; flechas y cruceta llegando a los
atajos. Los ajustes y las partidas del responsable no cambiaron. Capturas:
`build/diag/sala-phase1/beta/controles/` (fuera del repositorio).

**Sin comprobar:** ningún mando físico en esta página; hardware real de
PlayStation y Switch Pro, incluido qué botón recibe el juego en cada uno; un
mando de modelo desconocido; distribuciones de teclado distintas de la del equipo
de desarrollo; mantener un botón de pestaña al terminar una captura; una tecla
reasignada usada en una partida. Sin revisión independiente.

### Controles, revisión visual (28 nov 2026)

**Valoración de diseño del responsable** sobre la página anterior: conservar el
estilo Sala y el dibujo del teclado; dar a cada mando su propia silueta frontal,
con el Xbox 360, el Switch Pro Controller y el DualShock 4 como modelos; las
teclas con solo su inscripción; las asignaciones en dos columnas tituladas. Es un
juicio sobre el diseño, no el resultado de una prueba. La reasignación de mandos
sigue sin decidir. Que una tecla reasignada a **J** llegue al juego como A del
jugador 2 está **pendiente de confirmación del responsable**.

* Mandos (`src/fs_controls.cpp`, dibujados): un contorno por modelo con sus
  empuñaduras, sticks, cruceta (disco, cruz lisa, cuatro brazos), botones
  frontales y centrales (Back/Start y Guide; –/+, Capture y Home; SHARE/OPTIONS,
  panel táctil y PS). El ABXY de Nintendo va como en el mando. Cada línea termina
  en su botón. Las acciones son las mismas de `kPadMap`.
* Teclado: las teclas usadas van teñidas; la de la asignación enfocada o bajo el
  ratón, rellena; la que se está capturando, contorneada. Debajo, **Tecla del
  teclado** y **Control de GBA**, una fila por acción que captura una tecla nueva;
  dibujo y tabla cambian en el mismo fotograma. El dibujo y los títulos se quedan
  arriba mientras la lista pasa por debajo, se van con el final de la lista y
  vuelven cuando las flechas regresan a ella. Los atajos conservan su sección.

**Comprobado (28 nov 2026)** con guion sobre copias de prueba, ventana oculta:
compilación sin avisos, las siete pruebas `fs_`; cada dispositivo a 800×600 en
oscuro y claro y a 1100×880 en español oscuro, con las etiquetas leídas en las
capturas; A reasignado a J cambiando solo esa línea de `keybinds.ini`; bajar y
subir por la lista, entrar en los atajos y volver con teclas y un mando virtual;
un clic sobre el dibujo que no llega a las filas de debajo. Los ajustes y las
partidas del responsable no cambiaron. Capturas:
`build/diag/sala-phase1/beta/controles-v2/` (fuera del repositorio).

**Sin comprobar:** la mirada del responsable sobre esta revisión; mandos físicos;
el parecido juzgado por alguien con cada modelo en la mano; el desplazamiento con
la rueda sobre la lista. Las flechas enviadas por un guion sin fotogramas entre
ellas se saltan la lista; con uno o tres fotogramas entre ellas la subida acaba en
la misma fila que pulsando despacio (no se probó mantener una tecla o la cruceta
físicas). Sin revisión independiente.

### Controles: carcasas de Xbox 360 y Switch Pro (28 nov 2026, alfa de multijugador local)

**Nombre:** desde esta entrada la etapa actual se llama **alfa de multijugador
local**. Las entradas anteriores, la carpeta de capturas `beta/` y un texto del
launcher («Sin efecto en esta beta») siguen diciendo beta; es la misma etapa.

**Valoración de diseño del responsable** sobre la revisión visual: el teclado ya
comunica bien la relación entre tecla física y botón de GBA; conservarlo, igual
que el DualShock 4 actual. Rehacer el Xbox 360 y el Switch Pro para distinguir
ambos **con los nombres de las pestañas tapados**. Ese criterio está **pendiente
del juicio del responsable**.

Redibujados en `src/fs_controls.cpp` a partir de fotografías frontales de
Wikimedia Commons, solo consultadas y fuera del repositorio («Xbox 360 Elite
Controller», «Xbox 360 Controller (8440887221)», «Nintendo Switch Pro Controller
Zelda», una edición especial, y «Nintendo-Switch-Pro-Controller-FL»).

| | Xbox 360 | Switch Pro |
| --- | --- | --- |
| Borde superior | dos jorobas con un hundimiento | casi recto |
| Base y empuñaduras | un solo arco, empuñaduras redondas de una pieza con la carcasa | base plana, empuñaduras largas como piezas aparte tras una costura diagonal |
| Hombros | banda sobre cada joroba, gatillo redondeado | botón poco curvo, pieza plana detrás |
| Cruceta | cruz que sale de un disco | cruz lisa con cuatro flechas |
| Sticks | sobre abultamientos, cuatro puntos en la tapa | borde ancho, centro hundido |
| Centro | Back, Start y un Guide grande | –, +, Capture y Home |

Cada línea sigue terminando en su botón; las acciones, las ayudas y los otros dos
dibujos no cambian.

**Comprobado (28 nov 2026)** con guion sobre copias de prueba, ventana oculta:
compilación, las siete pruebas `fs_`; siete capturas de teclado y DualShock 4
idénticas píxel a píxel a las de la entrega anterior; los dos mandos redibujados a
1100×880 y 800×600 en español oscuro y claro, con etiquetas y finales de línea
revisados en las capturas. Los ajustes y las partidas del responsable no
cambiaron. Capturas, con ambos mandos juntos a la misma escala (`comparacion-*`,
`-tapada` con los nombres de las pestañas tapados):
`build/diag/sala-phase1/alfa/controles-v3/` (fuera del repositorio).

**Sin comprobar:** el juicio del responsable; mandos físicos; el parecido juzgado
por alguien con cada modelo en la mano. Sin revisión independiente.

### Página de Multijugador local (28 nov 2026, alfa de multijugador local)

Petición del responsable: el multijugador local en la propia ventana del
launcher, en filas con el estilo Sala, con el dibujo y el color de cada puesto; la
palabra «beta» en pantalla pasa a «alfa»; mover los puntos de las líneas de –/+
del Switch Pro para que ambos signos se lean a 800×600.

**La página** (`src/fs_sala.cpp`) sustituye al diálogo sobre Inicio. La abren la
tarjeta de Inicio y el enlace de Ajustes; Volver, Escape o B regresan a Inicio.

* Título y **Jugadores** 2–4 en una línea; el número elegido toma el primer foco.
* Una fila por jugador activo: dibujo y **P1**–**P4** en el color del puesto (P1
  verde, P2 rojo, P3 azul, P4 morado), la partida o **Invitado (no se guarda)**, el
  mando y **Teclado**. Una partida o un mando sirven a un solo jugador, como antes;
  mantener un botón del mando de una fila la contornea y dice *pulsado*.
* Tamaño y proporción de imagen en una línea; **Empezar** y **Partidas** abajo,
  junto a los avisos (sin dispositivo, guardado ilegible, 4 jugadores en 16:9) o,
  si no hay, la ayuda de la opción enfocada.
* La primera visita da al jugador N la N-ésima partida en uso. Las siguientes,
  desde Partidas, Inicio u otra pestaña, conservan el reparto mientras el launcher
  esté abierto; una partida que ya no está convierte en invitado solo a su jugador.
  Después de una partida jugada los archivos se reparten de nuevo, como antes.
* **Los botones de pestaña no actúan en esta página** y sus ayudas no los muestran:
  un botón pulsado para saber de quién es un mando no debe sacar de ella. Las
  pestañas siguen respondiendo al ratón. **B** en el mando que navega sigue
  volviendo.
* La pantalla de partidas independiente (la de respaldo) conserva su diálogo
  Multijugador.

**Dibujos** (`src/fs_link_sprites.*`), opcionales: `link_p1.png` a `link_p4.png`
(64×64 como máximo, transparentes) en `local/sprites/links/` junto al ejecutable o
una carpeta más arriba; se pintan con un número entero de píxeles de pantalla por
píxel. Un archivo que falte o no se pueda leer deja esa fila solo con su etiqueta.
Son archivos locales del responsable, derivados de las hojas «GCN Palette» de
*Four Swords Adventures* (el primer fotograma frontal de *Walking*, 16×26, en el
mismo sitio en las cuatro) con un guion que también está en `local/`. **No
confirmarlos ni distribuirlos nunca.**

**Comprobado (28 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)** con guion sobre copias
de los ajustes y de la partida, launcher oculto, mandos virtuales: compilación, las
siete pruebas `fs_`; tres jugadores con dos mandos y un teclado a 1100×880 y
800×600; cuatro jugadores a 800×600 en español oscuro y claro y en inglés oscuro,
con los cuatro dibujos y Empezar visibles sin desplazar, también con dos avisos;
sin dibujos, y con dos presentes y uno ilegible; los dibujos encontrados una
carpeta más arriba; *pulsado* en la fila del segundo mando virtual (un cambio
temporal del gancho de pruebas mantuvo su botón y se revirtió); las listas con una
partida ocupada; el reparto conservado al pasar por Partidas e Inicio; borrar una
partida asignada; LB/RB sin salir y B saliendo; un guardado ilegible desactivando
Empezar; sin guardado; el enlace de Ajustes; el diálogo independiente en un arnés
temporal. Un arranque local desde la página, en ventana y sin sonido, cerrado a los
15 s: el registro decía `3 players, files guest,1,guest, keyboard: player 3`, los
ajustes se guardaron y la partida de prueba no cambió. El Switch Pro a 800×600 en
ambos temas; las capturas de teclado, Xbox y PlayStation comparadas salieron idénticas
a las de la entrega anterior. Los ajustes y las partidas del responsable no cambiaron.
Capturas: `build/diag/sala-phase1/alfa/local/` y `.../controles-v4/` (fuera del
repositorio).

**Sin comprobar:** mandos físicos; la mirada del responsable sobre la página;
nombres reales de mandos, más largos que los virtuales; escalas de pantalla
distintas de la del equipo de desarrollo; terminar una partida iniciada desde la
página y volver. Sin revisión independiente. Visto y sin cambiar: la fila de idioma
de Ajustes sigue diciendo que Controles se queda en inglés.

### Multijugador local: identificación, pestañas y nota de idioma (28 nov 2026, alfa)

Petición del responsable; sustituye dos puntos de la página anterior.

* **Los botones de pestaña vuelven a actuar en Multijugador local** (LB/RB, Q/E),
  salvo con una lista o un diálogo abierto, como en todas las páginas.
* **La identificación usa un solo botón**, el *Back* de SDL, al que el launcher no
  da uso: una columna **Identificar** lo nombra según el mando de cada fila (Back;
  Vista en Xbox One; SHARE, Crear o Select en PlayStation; – en Switch). Al
  mantenerlo se rellena la etiqueta, se contornea solo esa fila y dice *pulsado*;
  los demás botones no encienden nada. La lista de mandos cerrada muestra número y
  nombre, para que quepa; abierta, como antes.
* El reparto se conserva al pasar por Partidas, Inicio y otras pestañas (como
  arriba).
* La nota de idioma dice lo que sigue en inglés en español: el contenido de
  Archivos del juego, Más opciones del teclado, algunos nombres de teclas, los
  diálogos del launcher original y los errores del guardado (también Netplay y
  Mods si se ofrecen). Su fila crece con el texto, y llegar a ella con las flechas
  desplaza hasta el final de la página.
* «Beta» pasa a «alfa» en el README y la guía de pruebas donde describen la
  versión actual.

**Comprobado (28 nov 2026)** con guion sobre copias de prueba, ventana oculta,
mandos virtuales: compilación, las siete pruebas `fs_`; *Back* mantenido en el
mando que navega y en un segundo encendiendo solo su fila sin salir de la página
(un cambio temporal del gancho de pruebas lo mantuvo y se revirtió); *Y*
mantenido sin encender nada; los nombres en cuatro tipos de mando, en español
oscuro e inglés claro a 800×600; RB y LB desde Local, y sin efecto con una lista
abierta (también E y Q); la fila de idioma en ambos idiomas a 800×600; las
páginas en español de Archivos del juego, opciones del teclado y error de guardado
leídas para redactar la nota. Capturas:
`build/diag/sala-phase1/alfa/identificar/` (fuera del repositorio).

**Sin comprobar:** un mando físico (sigue la prueba del responsable); lo que
envían de verdad Vista, SHARE, Crear y –, y si Steam o un controlador se queda con
alguno; los diálogos del launcher original no se releyeron. Sin revisión
independiente.

### Multijugador local: iconos de actividad por dispositivo (28 nov 2026, alfa)

Petición del responsable: ver de un vistazo qué dispositivo está enviando entrada.

* Una columna **Entrada** muestra un icono de mando en la fila con mando asignado y
  uno de teclado en la fila del teclado; con ambos, uno sobre otro. Neutros en
  reposo; solo el icono del dispositivo que envía entrada pasa a una insignia
  verde. Un mando asignado y no conectado muestra el icono neutro.
* «Entrada» es **lo que lee el juego** (`src/fs_activity.*`): las teclas que
  `keybinds.ini` [player1] da a las diez entradas de GBA y, en un mando, los botones
  de `fs_pad_map.h` y el stick izquierdo más allá de la zona muerta del juego local
  (`pad_buttons`, ahora compartida con la sesión). Las demás teclas, X, Y, los
  gatillos y el stick derecho no encienden nada; el ruido del stick dentro de la
  zona muerta tampoco.
* Encendido mientras se mantiene, y al menos 200 ms desde el comienzo de una
  pulsación; un observador de eventos de SDL recoge la que empieza y termina entre
  dos fotogramas.
* Los iconos solo miran. Las teclas y botones que además navegan (flechas, Intro,
  la cruceta) los encienden mientras navegan. La identificación no cambia: mantener
  *Back* contornea toda la fila (es también el Select del juego, así que el icono
  del mando también se enciende).
* Para hacer sitio, la lista de partidas conserva un ancho mínimo y la de mandos es
  algo más estrecha: a 800×600 los nombres largos de mando se cortan antes.

**Comprobado (28 nov 2026, `FSR_LOCAL_IRIS=OFF`):** compilación y las ocho pruebas
`fs_`, con la nueva `fs_activity` (mandos virtuales, eventos de teclado inyectados y
una tabla de estado de teclas: toques, pulsaciones mantenidas, ambos dispositivos a
la vez, teclas y botones sin uso, ruido de stick, reasignación). Con guion sobre
copias de prueba con A en J, ventana oculta a 800×600, mandos virtuales: mando en P1
y teclado en P2, cada uno solo, ambos, al soltar, toques cortos, ruido, el stick,
*Back*, tema oscuro y claro; una fila con ambos dispositivos, cuatro jugadores,
inglés claro. Las teclas, botones y sticks mantenidos salieron de un cambio temporal
del gancho de pruebas, revertido después. Capturas:
`build/diag/sala-phase1/alfa/entrada/` (fuera del repositorio).

**Sin comprobar:** un mando o un teclado físicos (las teclas mantenidas se
escribieron en el estado de teclas de SDL), la deriva de un stick real, la ventana
del launcher sin foco, escalas de pantalla distintas de la del equipo de desarrollo.
Sin revisión independiente.

### Multijugador local: los jugadores corren en el sitio (28 nov 2026, alfa)

(30 nov 2026: las imágenes locales opcionales y las filas que se describen aquí ya
no existen; las tarjetas leen los Links de la ROM del jugador, más abajo.)

Petición del responsable, antes del menú de Esc: los Links de Multijugador local
corren siempre, al mismo ritmo se usen o no sus dispositivos.

* Archivos locales opcionales, como antes: `link_pN_walk0.png` a
  `link_pN_walk5.png` en `local/sprites/links/`. Son los seis fotogramas frontales
  de *Walking* de las hojas «GCN Palette», en un lienzo de 16×28 con la fila más
  baja de cada uno abajo, de modo que los pies no se mueven y el cuerpo rebota un
  píxel en los fotogramas 2 y 5, como está dibujado. Las cuatro hojas tienen la
  misma geometría. Los genera `local/sprites/derive_links.ps1`. **No confirmarlos
  ni distribuirlos nunca**, ni capturas destinadas a publicarse que los muestren.
* Un jugador sin los seis, del mismo tamaño, muestra el `link_pN.png` fijo; sin
  este, solo la etiqueta.
* Un reloj para los cuatro, 83 ms por fotograma (cinco fotogramas a 60 Hz; las
  hojas no indican tiempos): un ciclo dura medio segundo y todas las filas van en
  el mismo paso, también una añadida después.
* El bucle del launcher en reposo dibuja unos 40 fotogramas por segundo, lo que
  mostraría los pasos de forma irregular: cuando faltan 34 ms o menos para un
  cambio, la página despierta el bucle y marca el ritmo la pantalla. No mientras la
  ventana está minimizada.
* Se siguen pintando píxel a píxel con un número entero de píxeles de pantalla (el
  doble al 100 %). Las filas pasan de 56 a 60 y la página se aprieta un poco, para
  que cuatro jugadores, dos avisos y Empezar quepan en 800×600.

**Comprobado (28 nov 2026, `FSR_LOCAL_IRIS=OFF`):** compilación y las ocho pruebas
`fs_`; con guion sobre copias de prueba y mandos virtuales a 800×600: cuatro
jugadores en oscuro, en claro con dos avisos, y solo con los dibujos fijos. Un clip
de 18 segundos del launcher real en ventana visible (cuatro jugadores, mando en
P1, teclado en P2; unos 5 s en reposo, luego cada uno y luego ambos; la entrada
salió de un cambio temporal del gancho de pruebas, revertido después). En su
grabación, muestreada unas 59 veces por segundo, el primer y el cuarto dibujo
cambiaron siempre a la vez, y los pasos midieron 83 ms de media (de 67 a 88) tanto
en reposo como con entrada. Clip y tira de fotogramas:
`build/diag/sala-phase1/alfa/links/` (fuera del repositorio).

**Sin comprobar:** la valoración del responsable del ritmo y los iconos; el uso de
procesador de la página con los fotogramas añadidos; escalas de pantalla distintas
de la del equipo de desarrollo y otras frecuencias de refresco; un mando físico
mientras corren los dibujos. Sin revisión independiente.

### Multijugador local: menú de pausa (28 nov 2026, alfa)

*Su distribución se sustituyó el 2 dic 2026: véase «menú de pausa rediseñado» más
abajo. Se mantiene el comportamiento que figura aquí (ningún GBA corre con él
abierto, Esc o B un paso atrás, la retención al soltar, los ajustes solo de la
sesión, la confirmación).*

Petición del responsable: Esc pausa a todos los jugadores y abre un panel Sala en
la ventana del juego, sobre la imagen, con el foco en Reanudar, los ajustes de
pantalla disponibles durante la partida y la vuelta al launcher con confirmación.

**Antes:** en una sesión local Esc cerraba el programa entero (la ventana del motor
lo trata como «salir»).

* `src/fs_pause.{h,cpp}`, dibujado con Dear ImGui en un contexto propio mediante
  `HostWindow::set_host_ui()` del motor (parche 0007). Tema e idioma son los del
  launcher (`fsr_launcher_ui.ini`).
* Mientras está abierto **no avanza ninguna GBA** y la ventana no recibe teclas,
  botones ni atajos. Esc o B retroceden un paso: salen de la confirmación o vuelven
  al juego. Se maneja con teclado, ratón y cualquier mando conectado. Los mandos no
  lo abren: solo se abre con Esc.
* **Retención al soltar** (`ReleaseGate`, `src/fs_pads.h`): lo que un jugador
  mantiene al reanudar, como Intro (Start) o la A con la que eligió Reanudar, no
  llega al juego hasta que lo suelta.
* Ajustes, **solo para esa partida** (no se escribe nada): pantalla completa,
  tamaño de ventana (1×–6×, en ventana), tamaño de imagen, modelo de color de
  pantalla y FPS en la barra de título. No se ofrecen: la proporción (las vistas
  16:9 se preparan al empezar), el filtrado lineal (el juego local compone su
  imagen) ni el volumen (no se pidió).
* **Volver al launcher** (Cancelar seleccionado) termina la sesión como salir desde
  el juego, fusionando lo guardado. Sin launcher (`--local`) el botón cierra el
  juego y así lo dice.
* En una ventana demasiado baja para el panel a un tamaño legible, este se desplaza
  con el foco.

**Comprobado (28 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`):** compilación y las ocho
pruebas `fs_` (la retención, en `fs_pads`). En copias de prueba:
* Las mismas entradas grabadas y el mismo guardado inicial, hasta el fotograma
  1.900, sin el menú y abriéndolo dos veces a mitad (fotogramas 999 y 1.198):
  imagen final, registro de entradas y guardado **idénticos**.
* Desde el launcher, ventanas ocultas, teclas inyectadas y un mando virtual,
  mediante un gancho de pruebas temporal revertido después: abrirlo dentro de una
  fase, moverse, cambiar tamaño de imagen, modelo de pantalla y tamaño de ventana,
  reanudar manteniendo Intro y más tarde A (ninguno llegó al juego; una pulsación
  posterior sí), B y la cruceta, Cancelar seleccionado, Esc cancelando y la
  confirmación reabriendo el launcher con las elecciones de Local conservadas;
  español oscuro. Inglés claro y una ventana de 642×214 con desplazamiento, en una
  repetición sin launcher.
* El ejecutable final, sin cambios, en una ventana visible a la que se envió el
  mensaje de Windows de la tecla Esc: se abrió, luego se cerró y la partida siguió.

Capturas: `build/diag/sala-phase1/alfa/pausa/` (fuera del repositorio).

**Sin comprobar:** un teclado o mando físicos usados por una persona; cambiar a
pantalla completa desde el menú; la lectura de FPS; cuatro jugadores o 16:9 con el
menú; escalas de pantalla distintas de la del equipo de desarrollo; salir mientras
el juego escribe su guardado (el final de la sesión lo fusiona igual que al cerrar
la ventana); perder un mando con el menú abierto. Sin revisión independiente.

**Prueba del responsable (30 nov 2026).** El responsable terminó la prueba del
menú de pausa e informó de que **todo funcionó bien**; el informe no dice qué se
probó. Copia `local/prueba-pausa/` (fuera del repositorio): el ejecutable del 28
nov (mismo SHA-1 que en `build\`), los ajustes del responsable con el juego local
en 2 jugadores (mando 1 como P1, teclado como P2) y una copia del guardado. Leído
de su sesión `2026-11-30_11-03-35` (3:2, 4× ajustado, pantalla completa sin
bordes, pantalla raw, partida 1 e invitado):

* El menú se abrió diez veces, fotogramas 2323–8545; cada muestra de 600
  fotogramas entre 1800 y 8400 tiene a ambos jugadores en una fase (modo 2, fase
  4). Solo se abre con Esc.
* Cambiado desde el menú: modelo de color de pantalla; tamaño de imagen a entero y
  de vuelta a ajustado (aquí ambos dieron vistas de 960×640); pantalla completa
  desactivada y luego activada; la lectura de FPS activada. El tamaño de ventana no
  se cambió.
* La vuelta al launcher se confirmó en el fotograma 8545 y el launcher volvió a
  abrir el mando. El guardado de prueba y los ajustes y el guardado originales no
  cambiaron (SHA-1).
* Entradas: P1 usó varios botones, P2 solo Start (tres pulsaciones). No había
  ningún botón del juego mantenido en ninguna apertura; la siguiente entrada
  registrada llegó 35–143 fotogramas después de cada reanudación que la tuvo. El
  registro solo guarda lo que llega al juego: no muestra si actuó la retención al
  soltar, qué dispositivo se movió por el menú ni qué estaba seleccionado en la
  confirmación.

Visto en ese registro, no comunicado por el responsable:

* La sesión empezó sin mando, aunque el launcher lo había abierto; P1 lo recibió
  entre los fotogramas 582 y 600. El paso de eventos se detuvo 121,3, 115,5, 411,8,
  172,1 y 127,7 ms en los fotogramas 532, 545, 577, 582 y 673. Causa no
  establecida.
* En ventana desde el menú, la ventana midió 1928×640 en una pantalla de 1920×1080
  (4×, 2 jugadores), 8 píxeles más ancha que la pantalla. Cómo se vio no consta.

Una sesión de `build\` del 29 nov (4 jugadores, sin mando, en la sala de enlace,
modo 9) también muestra el menú usado para los FPS, el tamaño de imagen, la
pantalla completa, el modelo de pantalla y la vuelta confirmada; no se comunicó
ninguna valoración sobre ella.

**Sigue sin comprobar:** el menú dentro de una fase con cuatro jugadores, o en
16:9; perder un mando con el menú abierto; salir durante una escritura del
guardado; otras escalas de pantalla; el ajuste de tamaño de ventana usado por una
persona. Sin revisión independiente.

### Multijugador local: menú de pausa rediseñado (2 dic 2026)

Petición del responsable: un panel amplio en la ventana del juego, con la partida
detenida y ligeramente oscurecida detrás, organizado como el menú de referencia de
Ship of Harkinian: cabecera con **Pausa** y **Reanudar** (con el foco al abrir),
las categorías **Partida** y **Pantalla** a la izquierda y las opciones de la
seleccionada a la derecha; la tipografía, los colores, el foco y las transiciones de
Sala; teclado, ratón y mando; las ayudas del dispositivo en uso; Esc y B como
antes; el botón que confirmó Reanudar soltado antes de que el juego vuelva a
leerlo.

* **Panel.** 780×500 unidades de diseño, escalado a la ventana (de 0,75× a 1,75×,
  con la altura de la ventana entre 720 por encima de 1×): 780×500 píxeles a
  800×600, 1170×750 a 1920×1080. Centrado, con el fondo opaco al 82 %
  (`kPanelAlpha`) sobre un oscurecimiento del 40 % de toda la ventana (`kDim`). Una
  ventana demasiado pequeña desplaza las opciones.
* **Cabecera.** *Pausa* con una línea debajo (todos los jugadores están en pausa, o
  el jugador al que le falta el mando) y **Reanudar** a la derecha, en el color de
  acento y con el foco al abrir.
* **Partida.** *Volver al launcher* (*Cerrar el juego* si no hay launcher). Un
  diálogo sobre el panel pide confirmación con **Cancelar** seleccionado y el botón
  que confirma en el color de aviso.
* **Pantalla.** Una insignia *Solo esta sesión* y una línea: se pierde al volver al
  launcher o cerrar el juego, los Ajustes del launcher no cambian. Grupo
  *Ventana*: Pantalla completa, Tamaño de ventana (1×–6×, solo en ventana), FPS en
  la barra de título. Grupo *Imagen*: Tamaño de imagen, Modelo de pantalla. Los
  mismos cinco ajustes de antes; la proporción se elige antes de empezar (se dice
  bajo la lista). La categoría y su página se conservan entre aperturas de una
  sesión.
* **Navegación.** Explícita, no la de Dear ImGui por posición en pantalla, que
  dependía del camino seguido (una fila junto a un control más alto no siempre se
  alcanzaba): arriba y abajo recorren en orden los controles de una columna,
  derecha va de una categoría a sus opciones e izquierda vuelve, izquierda y
  derecha cambian el valor de Tamaño de ventana y de Modelo de pantalla, Q/E o
  LB/RB cambian de categoría, y un clic funciona en todas partes. Esc o B: salen de
  la confirmación y, si no, reanudan. Teclado, ratón y todos los mandos se mueven en
  él. El pie muestra el dispositivo en uso (teclado, Xbox, Switch, PlayStation) con
  *Categorías* para Q/E. El foco se da a un control justo después de dibujarlo
  (`ImGui::SetFocusID`); `SetKeyboardFocusHere` no surtía efecto cuando coincidía
  en el mismo fotograma con una pulsación de izquierda o derecha.
* **Transiciones** de Sala (`src/fs_motion.*`, `src/fs_tween.h`, tiempo real): el
  anillo de foco se desliza (120 ms), la página de opciones aparece y sube al
  cambiar de categoría (170 ms; la cabecera y la lista de categorías no se
  mueven), la confirmación aparece y sube (170 ms) y se va (150 ms), y el propio
  panel aparece y sube al abrirse (170 ms). Al cerrarse no hay transición: el
  juego debe seguir de inmediato.
* **Retención al soltar** (`ReleaseGate`): sin cambios. Se arma cada vez que el
  menú se cierra, por Reanudar, Esc, B o un clic, y retiene del juego lo que un
  jugador mantiene hasta que lo suelta.
* Archivos: `src/fs_pause.{h,cpp}` reescritos; `fs_motion` tomó un argumento
  opcional para no tocar el bucle del launcher, y `fs_controls` una palabra
  opcional para la ayuda de Q/E.

**Ayuda de prueba.** `FSR_PAUSE_SCRIPT` maneja el menú en una sesión sin ventana
visible (`SDL_VIDEODRIVER=dummy`: renderizador por software, una ventana de
cualquier tamaño) con órdenes separadas por `;`, una por paso (un fotograma
presentado): `wait:N`, `size:WxH`, `open`, `close`, `escape`,
`key:Down|Up|Left|Right|Return|E|Q`, `pad:Down|Up|Left|Right|A|B|L1|R1`,
`device:keyboard|xbox|switch|playstation`, `category:0|1`, `launcher:1|0`,
`click:X,Y` y `shot:RUTA` (un BMP de lo que muestra la ventana). Con ella activa el
menú escribe además por stderr qué control tiene el foco y qué hizo cada
pulsación. Sin la variable no se ejecuta nada.

**Comprobado (2 dic 2026, Windows, `FSR_LOCAL_IRIS=OFF`).**

* Compilación sin avisos; las nueve pruebas `fs_`.
* Sesiones sin ventana visible con dos invitados sobre una fase real (la primera,
  desde cerca del fotograma 2.400; el menú en el fotograma 2.724): capturas de
  Pantalla y de Partida a 800×600 y 1920×1080, en inglés y en español, oscuro;
  800×600 en español claro.
* Mismas entradas y guardado con el menú abierto dos veces (fotogramas 2.702 y
  3.003, con teclas, un cambio de categoría, Intro en un control y Esc) y sin
  abrirlo: la imagen final, el registro de entradas y el guardado son
  **idénticos**; el juego no corre mientras está abierto.
* Foco con teclado (cada control en los dos sentidos, los extremos donde no hay
  nada más allá, izquierda desde una fila simple hasta su categoría, derecha hacia
  la página, los cambios de valor, Q/E) y con órdenes de mando (cruceta, A, B): como
  se lista arriba. La confirmación: Cancelar con el foco, derecha e izquierda entre
  sus botones, Esc y B cerrándola con el menú todavía abierto, confirmar terminando
  la sesión.
* Reanudar con Intro, con A, con Esc, con un clic en él y con B: cinco aperturas,
  cinco cierres.
* **Cuánto duran los cambios.** Los cinco ajustes cambiados desde el menú en una
  sesión (pantalla completa activada y desactivada, ventana 4×, lectura de FPS,
  tamaño de imagen entero, el modelo *sin luz*), cada uno aplicado y registrado;
  `config.ini`, `fsr_local_settings.ini` y `keybinds.ini` sin cambios, byte por byte
  y en hora.
* **Desde el launcher**, en una ventana de juego visible (unos segundos, sin sonido):
  Multijugador local, dos invitados, Empezar, el menú en el fotograma 242, Partida,
  *Volver al launcher*, la confirmación (Cancelar seleccionado), confirmar:
  *back to the launcher confirmed* y el launcher de nuevo a la vista; los dos `.sav`
  sin cambios. `config.ini` tiene los mismos ajustes después (el launcher reescribe
  ese archivo al arrancar; los bytes difieren solo en los finales de línea).

**Lo que muestran las capturas** (lectura mía, no del responsable): a 1920×1080 las
opciones se leen bien y la fase sigue reconocible a través del panel; a 800×600 el
panel casi llena la ventana y la fase, una banda en el centro, se ve tenue detrás, y
las líneas grises pequeñas sobre partes claras de la imagen son las que peor se
leen. Con opacidad del 90 % la fase se reconocía peor en los dos tamaños; con el
80 %, mejor. Los iconos de ayuda del pie conservan su tamaño fijo, así que a 1080p
se ven pequeños. Capturas: `local/prueba-dos/capturas/f800*.png`, `f1080*.png`
(fuera del repositorio).

**Sin comprobar:** un teclado o un mando físicos usados por una persona (las
órdenes de mando son teclas de Dear ImGui con la bandera de mando del backend
puesta por la ayuda de prueba, no eventos de mando de SDL); el botón de confirmar
mantenido al reanudar (la retención no cambia y la cubre `fs_pads`, no se ejercitó
aquí de principio a fin); cuatro jugadores; 16:9; otras escalas de pantalla; perder
un mando con el menú abierto; pantalla completa desde el menú en una pantalla real
(la pantalla sin ventana visible es de 1024×768); cómo lo ve el responsable. Sin
revisión independiente.

### Juego local: volumen del juego en el menú de pausa (2 dic 2026)

*Por qué.* El responsable comunicó (de segunda mano, desde el ordenador de un amigo) que
el candidato 2 arrancó con el sonido muy alto y hubo que salir de la partida para bajarlo.
El launcher arrancaba al 100 % y el menú de pausa no tenía volumen.

*Qué.* Pausa → Partida tiene un deslizador *Volumen del juego* (inglés: *Game volume*), de
0 a 100 % con el valor visible, encima de *Volver al launcher*, bajo un título *Sonido*.
Es el volumen del propio launcher: `config.ini` `[Launcher] volume`, la clave que lee y
escribe el seam del launcher del motor (`src/fs_volume.{h,cpp}`; el resto de líneas del
archivo se conserva tal cual). El deslizador se aplica a la ventana al momento
(`HostWindow::set_volume`, una ganancia sobre las muestras que se envían), así que lo que se
oye tras Reanudar es el nivel nuevo; se guarda en `config.ini` cuando el jugador lo suelta
(no en cada paso de una tecla mantenida ni de un arrastre) y al terminar la sesión; el
launcher carga ese archivo cada vez que se abre, así que muestra el mismo porcentaje al
volver y tras reiniciar el programa. Una escritura que falla se registra y se muestra bajo
el deslizador; el volumen se aplica igualmente en la sesión.

*Valor por defecto.* A una instalación nueva, sin `volume` en `config.ini`, se le da 50 %
antes de abrir el launcher (`fsr::volume::seed_default`, en `main()`, solo cuando arranca el
launcher). Un volumen guardado se respeta siempre, 0 % y 100 % incluidos, así que una
instalación que ya guardó 100 (todo el que usó el candidato 2 y empezó una partida desde el
launcher) lo conserva. El valor por defecto del motor (100) no cambia; sigue aplicándose a
`--local` sin launcher, que arranca con `--volume`.

*Controles.* Ratón: una pulsación o arrastre que empieza en la barra fija el valor; un clic
en otra parte de la fila empieza a ajustar. Teclado y mando: enfocar la fila, Intro o A
empieza a ajustar (el valor se muestra ‹ n % ›), Izquierda y Derecha lo cambian de 5 en 5 y
las flechas no mueven el foco mientras tanto. Intro, A, B o Escape terminan de ajustar y
dejan el foco en la fila, el menú abierto y el juego en pausa; otro Escape o B reanuda,
como antes. Sin ajustar, Izquierda vuelve a las categorías como en cualquier otra fila. Las
teclas rápidas de volumen siguen cambiando el de la ventana durante el juego (el menú las
sigue mientras está cerrado) pero no se guardan.

*Visto* (2 dic 2026; una compilación del árbol confirmado más este cambio, una copia de la
carpeta del candidato 2 con las partidas 1 y 4, la ROM leída en su sitio, el audio escrito
por el controlador de disco de SDL, el menú de pausa guiado con `FSR_PAUSE_SCRIPT`; la
escena es la del lobby, fotograma ~900, no una fase):
- Una carpeta sin `config.ini`: escribió `volume = 50`; Ajustes mostró 50 %.
- Menú abierto en el fotograma 902, de 50 a 20 con teclas (45, 40 … 20 en el registro),
  guardado, reanudado: *pause menu closed* en el fotograma 902. Frente a la misma sesión sin cambio, el audio de la ejecución
  cambiada tras la pausa midió **0,400** del RMS del control (20/50; antes de la pausa 0,999).
- Salir con *Volver al launcher*: `config.ini` `volume = 20`, y el launcher, de vuelta en
  el mismo proceso, mostró 20 %.
- Escape al ajustar: el menú sigue abierto, con el anillo de foco en la fila; Izquierda fue
  entonces a las categorías sin cambiar el volumen. Igual con la B y la cruceta de un mando
  (eventos de tecla de Dear ImGui puestos por la ayuda de prueba, no eventos de mando de
  SDL). Un clic en la barra puso 70.
- Hasta 0 % y salir; un proceso nuevo con 0 % guardado: el pico del audio de la sesión fue
  0 (con 50 %: unos 9.800), y el launcher mostró 0 %. Etiquetas en español vistas.
- Pruebas: `fs_volume` (casos de texto y de archivo, el valor por defecto, volúmenes
  guardados que se dejan, una escritura fallida); ctest `fs_` 9 de 9 en la copia limpia,
  10 de 10 en el árbol de trabajo (con `fs_iris`).

**No comprobado:** nada oído por altavoces ni por una persona; un mando real; un arrastre
del ratón (solo pulsar y soltar); una fase en vez de la escena del lobby; una carpeta del
programa de solo lectura (solo la escritura fallida de la prueba unitaria); `--local` sin
launcher; tres y cuatro jugadores, 16:9 y otros tamaños de ventana con la fila nueva;
revisión independiente.

### Primer arranque y archivos del juego, recorridos (30 nov 2026)

Petición del responsable: ver qué encuentra un jugador en una copia limpia antes
de cambiar el flujo. **El programa no se cambió.** El ejecutable del 28 nov con
`assets/`, en carpetas nuevas bajo `local/prueba-arranque/` (fuera del
repositorio; capturas en `capturas/`), launcher oculto, `LNG_SCRIPT`, mandos
físicos ocultos al proceso, sin audio. El diálogo de archivos de Windows **no** se
mostró: un punto de parada de gdb en `launcher_try_pick_file` devolvió la ruta y
el código del propio programa hizo el resto. Los archivos incorrectos se crearon
con ceros y texto; la ROM y la BIOS solo las abrió el programa. Ventana por
defecto 1100×880.

**Funciona.**

* Primer arranque: Inicio, foco en el juego local. Sin archivos, el juego local
  lleva a Game files con *Choose your game ROM and GBA BIOS first.*
* Una ROM incorrecta dice *ROM not recognized* con el motivo; un archivo que empieza
  como un ZIP y se llama `.gba` pide extraerlo. La ROM correcta dice *ROM verified*.
* La ROM y la BIOS se recuerdan al cerrar sin jugar; después el juego local abre.
* Sin guardado ambos jugadores son invitados; Start abrió una sesión en ventana
  (ruta del guardado fijada con `--save-path`), las dos GBA estaban en la sala de
  enlace (modo 9) en el fotograma 1200 y cerrar la ventana la terminó.
* Con el teclado al tamaño por defecto, una, dos y tres pulsaciones de abajo llegan
  a Browse For ROM, Import y el botón Browse de la BIOS.

**Dónde puede atascarse un jugador.**

* **Una BIOS incorrecta se rechaza sin ningún mensaje** (tamaño erróneo, contenido
  erróneo y sobre una buena, que se conserva). Leído en el código: el panel System
  de GBA no dibuja el motivo que el modelo guarda.
* **Una ruta de BIOS recordada o preestablecida que no sirve** (un archivo de
  contenido erróneo nombrado en `bios.cfg`; el `game.toml` del repositorio junto al
  programa, que nombra un archivo que no está): el juego local abre con normalidad
  y Start muestra *BIOS not ready to Play*, que habla de una compilación, un disco,
  unas herramientas y OpenBIOS. *Generate & rebuild* está desactivado. En el primer
  caso *Use OpenBIOS* borró la BIOS sin mensaje (se eliminó `bios.cfg`) y el
  siguiente Start llevó a Game files.
* Con ese `game.toml`, la primera visita a Game files informa además de *ROM
  unreadable… moved or deleted* sobre un archivo que el jugador nunca eligió.
* El mensaje de la ROM pide *The Legend of Zelda: Four Swords (USA)* y un SHA-1; no
  nombra el cartucho, *A Link to the Past & Four Swords*.
* Con ambos archivos aceptados, el aviso *Choose … first* sigue en pantalla, la
  BIOS solo muestra su ruta (sin marca de verificada) y la página no ofrece un paso
  hacia el juego local (la pestaña Play o Back).
* A 800×600 la fila de la BIOS queda bajo la parte visible; abajo pasa de Import a
  Back y la página no se desplaza (teclado; el mando virtual también acabó en
  Back). No se probaron otras combinaciones de teclas.
* Nada en Inicio dice que hacen falta archivos; en Game files el foco empieza en la
  pestaña, no en un botón.
* **Ubicación del guardado.** Sin `game.toml` el guardado es el nombre de la ROM
  con `.sav`, junto a la ROM: esta copia limpia listó dos partidas de un `.sav` que
  ya estaba allí mientras Game files decía *no save yet* (leído en el código: esa
  fila recibe la ruta fija por defecto). Con `game.toml` es `saves/` junto a él
  (leído en el código).
  *Actualización 2 dic 2026:* sin `game.toml` es ahora `saves\` en la carpeta del
  programa (sección 8.1). Visto en un ZIP candidato extraído, arranque normal sin
  argumentos: partidas 1 y 4 creadas, la 4 renombrada y reabierta, el `.sav` principal
  idéntico byte a byte donde debía; un archivo normal llamado `saves` dio "Progress
  cannot be saved: cannot create the folder <ruta>: Not a directory" con Empezar
  desactivado (a 800×600 la línea se corta y la página se desplaza; a 1100×760 se ve
  entera). No visto: un fallo con una sesión en marcha (detalle en título y diálogo),
  un Windows limpio, un doble clic real.

**Sin comprobar:** el propio diálogo de Windows; ratón o mando usados por una
persona; un equipo sin MSYS2; una BIOS recordada cuyo archivo ya no está (según el
código se descarta y aparece como requerida); crear un primer guardado en esta
copia; volver al launcher desde la sesión; español (estos paneles están en inglés,
arriba); rutas con caracteres no ASCII. Sin revisión independiente.

### Archivos del juego en el estilo Sala (30 nov 2026)

Petición del responsable: que un jugador nuevo sepa qué ROM necesita, vea cuándo
ha sido aceptada y pueda continuar a multijugador local desde la misma página.
Sustituye los paneles originales de esta pestaña.

* Una tarjeta nombra el cartucho (*A Link to the Past & Four Swords*, EE. UU.,
  `AZLE`, un `.gba` sin comprimir), pide una copia del cartucho propio y da su
  SHA-1.
* Una segunda tarjeta muestra el estado del archivo elegido, con una marca propia y
  no solo con el color: todavía ninguno; **aceptado**, con el nombre; o no
  aceptado, con el nombre y uno de tres motivos (archivo comprimido; ilegible;
  cualquier otro archivo). *Elegir ROM* abre el selector del propio launcher
  (`launcher_backend_browse_rom()`, añadida al parche de recomp-ui); *Copiar
  datos* copia el informe del launcher, en inglés.
* **Continuar a multijugador local** se activa cuando el archivo es aceptado y
  abre la página Local. Justo después de elegir uno válido recibe el foco; sin
  ROM, Un jugador y Multijugador local llegan aquí con el foco en *Elegir ROM*.
* El aviso anterior *Elige primero la ROM del juego* ya no aparece en la
  compilación por defecto.
* **Importar y borrar la partida.** La fila de guardado original nombra un archivo
  fijo (`saves/four_swords_usa.sav`). La página ofrece el panel original (*Importar
  o borrar la partida*, en inglés) solo cuando ese es el archivo que usa el juego,
  como con el `game.toml` del repositorio; una copia sin él, como la de un jugador,
  no tiene ese botón. La ubicación del guardado no cambia y sigue pendiente. El responsable decidió
  mantenerlo así (30 nov 2026).
* La compilación `FSR_FREE_BIOS=OFF` añade la fila de BIOS original bajo la tarjeta
  de la ROM (no compilada).
* Español: la página está traducida; el panel de partida original y el selector
  integrado de reserva siguen en inglés, y la nota de idioma lo dice.

**Comprobado (30 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)** a 800×600, con guion
en carpetas nuevas, launcher oculto, mandos físicos ocultos y sin audio:
compilación y las ocho pruebas `fs_`; el parche sobre fuentes fijadas limpias de
recomp-ui da los archivos en uso. En español e inglés con teclado: sin ROM, un
archivo que empieza como un ZIP, uno erróneo, uno inexistente, una selección
cancelada, la ROM aceptada, Continuar, Esc y otra vez la pestaña. Inglés claro con
ratón e inglés oscuro con mando virtual, ambos hasta la página Local. En español:
reapertura con la ROM recordada, flechas hacia abajo y la nota de idioma. En
español e inglés con `game.toml`: el botón de la partida, el panel original y la
vuelta; en español, con ese archivo nombrando una ROM que no está. Nada obligó a
desplazar Archivos del juego. Los ajustes y guardados del responsable no
cambiaron. El diálogo de archivos lo respondió, y el portapapeles lo interceptó,
gdb conectado después del arranque: lanzar el programa bajo gdb esa tarde dejaba a
menudo esperando al launcher oculto (causa sin establecer; una ejecución sin gdb
no se atascó). Capturas: `local/prueba-sala-archivos/` (fuera del repositorio),
que guarda también el ejecutable anterior en `antes/`.

**Sin comprobar:** el propio diálogo de Windows; una persona, un mando físico o una
ventana visible; pulsar Empezar tras Continuar en esta compilación (el recorrido
hasta una fase de la sección 8.2 usó la anterior); Import y Clear del panel
original; el selector integrado; la compilación `OFF`; Linux; otras escalas de
pantalla; rutas no ASCII. Sin revisión independiente. Visto de nuevo: sin
`game.toml`, la página Local lista las partidas de un `.sav` que ya esté junto a
la ROM.

### Multijugador local con tarjetas de jugador: exploración (30 nov 2026)

Petición del responsable: explorar una tarjeta por jugador (distribución al modo de
Castle Crashers, con el diseño de Sala) y averiguar primero si cada tarjeta puede
mostrar el Link verde, rojo, azul o morado leído localmente de la ROM que el
jugador ya eligió. Las hojas de GameCube quedan fuera del paquete público. **No
cambió nada en el programa.**

**Cómo se averiguó.** `FourSwordsLinkProbe`, cuatro invitados, hasta la fase del
tutorial; volcados de memoria para los sprites y una traza temporal en la sonda,
retirada después, sobre las escrituras en la memoria de vídeo y las paletas. La
ROM la cargó solo el programa. `GBARECOMP_DMA_WATCH_ADDR`, del motor, mostró que
estos tiles no se copian por DMA.

**Hallado** (ROM USA, SHA-1 `a272055a…`; direcciones como las ve la consola,
desplazamiento en el archivo = dirección − `0x08000000`):

* Los cuatro Links usan **los mismos gráficos**: idénticos en los 60 fotogramas
  seguidos comparados mientras los cuatro recibían la misma entrada de caminar.
  Cada jugador tiene su paleta OBJ (bancos 7–10: P1 verde, P2 rojo, P3 azul, P4
  morado) y 32 tiles propios en memoria de vídeo (desde los tiles 0, 32, 64, 96).
* Los tiles son **4bpp sin comprimir**, copiados desde la ROM con `CpuFastSet`;
  las 1.408 palabras comprobadas coinciden con la ROM en la dirección trazada.

  | Pose, mirando abajo | Dirección en ROM | Tiles |
  |---|---|---|
  | quieto | `0x084526D4` | 7 |
  | primer paso | `0x08452CF4` | 12 |
  | bucle de caminar, 9 poses | `0x08452E74`, `0x08452FB4`, `0x084530B4`, `0x084531B4`, `0x084532B4`, `0x08453434`, `0x08453574`, `0x08453674`, `0x08453774` | 10, 8, 8, 8, 12, 10, 8, 8, 8 |

* Cada pose de caminar duró **3 fotogramas del juego**; tras el primer paso, las
  nueve del bucle se repitieron cada 27 fotogramas. Se vio poco más de una vuelta
  antes de que los Links toparan con una pared.
* Paletas: **cuatro de 32 bytes** en `0x0844DD74`, `0x0844DD94`, `0x0844DDB4`,
  `0x0844DDD4` (P1 a P4), cargadas a través de EWRAM al empezar la fase; los
  colores 1–15 de cada una coinciden con los usados en pantalla. Entre jugadores
  solo cambian los colores 3, 4, 5 y 7 (y el 0, transparente).
* Las nueve poses, la de quieto y los cuatro colores caben en un mismo lienzo de
  18×25 con los pies en su sitio.

Es decir, el launcher podría leer unos 3 KB de la ROM verificada en direcciones
fijas, decodificarlos en memoria y dibujarlos, sin escribir ni distribuir nada.

(Respondido ese mismo día, sección siguiente.) **Sin averiguar entonces:** dónde guarda la ROM cómo se colocan las piezas de cada pose
(aquí leído de OAM; el programa lo necesita, de una tabla trazada o como números
en el código, que serían datos sacados del juego y es una decisión del
responsable); otras direcciones y acciones; si otro estado usa otras
paletas (irrelevante para leer direcciones fijas, sin comprobar); una segunda
vuelta completa del bucle.

**Maquetas** (HTML dibujado por un navegador sin ventana, no por el launcher):
`local/prueba-tarjetas/maqueta/`, cuatro jugadores a 1920×1080 y 800×600, más una
variante a 800×600 con un emblema del color del asiento en lugar del personaje
(en esta versión la alternativa es la etiqueta P1 a P4),
para cuando no se quiera o no se pueda mostrar. Cuatro tarjetas en la columna de
1180 de ancho, cada una con asiento y color, personaje o emblema, partida o
invitado, mando, botón de teclado, iconos de actividad y botón de identificación;
Jugadores, Imagen, Proporción, Empezar y Partidas se conservan. Los HTML animan el
caminar con un solo reloj para los cuatro, hagan lo que hagan los dispositivos.
Contienen gráficos del juego: **nunca subirlos ni distribuirlos**. Propuesto y sin
dibujar: con 2 o 3 jugadores, las demás tarjetas atenuadas en su sitio. Pendiente
de la revisión del responsable; la navegación con flechas y mando entre tarjetas
no está diseñada en detalle. Sin dibujar el tema claro ni el inglés.

### Multijugador local: cuatro tarjetas de jugador (30 nov 2026)

El responsable aprobó la fila de cuatro tarjetas, también a 800×600, pidió primero
averiguar cómo coloca el juego las piezas de cada pose y, si el ciclo podía
reconstruirse desde la ROM validada del jugador, implementar las tarjetas.

**Cómo las coloca el juego.** No calcula nada más que sumar la posición del
personaje: sigue tablas de la ROM. Hallado con una traza temporal en la sonda sobre
las escrituras del búfer de sprites, los campos de animación del objeto del jugador
y el código recompilado que los lee (`0x08000CFC`, `0x08003870`–`0x080038B2`); el
código de la sonda se restauró después.

| Tabla (ROM USA) | Dirección | Formato |
|---|---|---|
| Animaciones | `0x08003228` | por sprite y luego por animación, una lista de pasos de 4 bytes: fotograma, tiempo en fotogramas del juego, ajustes, indicadores; el indicador `0x80` la termina y le sigue un número de 16 bits de bytes que retroceder |
| Fotogramas | `0x080034E8` | +0 desplazamiento de los tiles; +`0x10` una tabla por fotograma: número de tiles, primer tile |
| Gráficos | `0x0844DD74` | empieza con las paletas de los cuatro jugadores; los tiles están aquí más el desplazamiento |
| Piezas | `0x0862F52C` | por sprite y luego por fotograma: un número y 5 bytes por pieza: x con signo, y con signo, forma-tamaño-volteos-bits altos del tile, tile, paleta |

Link es el sprite 0 y la caminata de frente es la animación 6: fotogramas 7 a 16,
3 fotogramas del juego cada uno, retrocediendo 36 bytes, así que **el 7 se muestra
una vez y se repiten del 8 al 16** (27 fotogramas). Son los datos del juego y
coinciden con lo observado.

**En el programa.**

* `src/fs_link_portraits.{h,cpp}` sigue esas tablas en una imagen de cartucho y
  rechaza lo inesperado sin leer fuera de ella. En el código solo hay direcciones:
  ningún píxel, color ni posición de pieza del juego.
* `src/fs_link_sprites.{h,cpp}` lee la ROM elegida, **solo si su SHA-1 es el
  esperado**, y dibuja el Link de cada puesto a un número entero de píxeles de
  pantalla, los cuatro con un mismo reloj. No se escribe nada en disco. Si no puede,
  cada tarjeta muestra la etiqueta **P1 a P4** en el color del puesto, dibujada
  con la fuente de la interfaz; las partidas y Empezar funcionan igual. Las
  comprobaciones de abajo se hicieron con un **emblema de Pedestal** en ese lugar
  (un símbolo que proviene de Recraft, según dijo el responsable el 1 dic 2026);
  **falta comprobar el permiso para distribuirlo**, así que el emblema y sus datos
  quedan fuera de esta versión, y la etiqueta no se ha visto en pantalla.
* Las imágenes opcionales de las hojas de GameCube ya no se leen.
* Tarjetas: puesto y retrato, partida o invitado, mando (número sobre nombre),
  teclado, iconos de actividad y botón de identificación (mantenerlo rodea la
  tarjeta con el color del puesto). Desaparecen los textos repetidos de la maqueta:
  sin palabras de cabecera y el teclado se nombra una sola vez. Un puesto en juego
  sin nada que lo mueva dice en su tarjeta *Conecta un mando o asigna el teclado*;
  se quitó el recuento de esos jugadores bajo las tarjetas.
* Con 2 o 3 jugadores las demás tarjetas siguen, atenuadas, con *No juega*; no
  tienen controles, así que teclas y mandos no llegan a ellas. Sus retratos siguen
  caminando (cambiado el 1 dic, sección siguiente).
* Las tarjetas ocupan la altura que queda; en esta página el pie mide 52 unidades
  en lugar de 62. A 800×600 los retratos se dibujan a 4×.

**Comprobado (30 nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`).**

* Compilación; nueve pruebas `fs_`, con la nueva `fs_link_portraits` sobre una
  imagen inventada.
* El decodificador, ejecutado sobre la ROM real, frente a los sprites que el juego
  había puesto en memoria de vídeo: **36 de 36 imágenes iguales píxel a píxel**
  (nueve poses, cuatro colores).
* Capturas del launcher a 800×600 (claro, inglés): cada tarjeta mostró las nueve
  poses, las cuatro a la vez, píxel a píxel en su color.
* Copias fuera del proyecto con el ejecutable, `assets/` y `licenses/`, launcher
  oculto, mandos físicos ocultos, sin audio. La ROM se quedó en su carpeta (no se
  permitió copiarla) y la partida fue una ruta dentro de la copia, así que no se usó
  ningún otro archivo de juego. ROM elegida en el diálogo (respondido por gdb
  conectado tras el arranque), Continuar, cuatro jugadores, Empezar: ventana
  **visible**, entradas grabadas, los cuatro en una fase en el fotograma 2400.
* Mandos virtuales: actividad de cada mando y del teclado, el botón de
  identificación mantenido (gancho de prueba temporal, retirado después), el aviso
  de mando desconectado, 800×600 y 1920×1080; 2 y 3 jugadores con las flechas sin
  entrar en las tarjetas atenuadas.
* Alternativa, haciendo fallar una vez al decodificador con gdb: emblemas (la versión local; la etiqueta de esta no se dibujó en esa prueba), partidas
  cambiadas con el ratón y Empezar hasta una sesión visible con una copia del
  guardado (sin cambios).
* El ejecutable no contiene rutas a imágenes de `local/`.

Capturas: `local/prueba-tarjetas/capturas/` (fuera del repositorio).

**Sin comprobar:** una persona; mandos físicos y sus nombres reales (los largos se
cortan); el ratón sobre cada control; la navegación con mando por las tarjetas más
allá de los recorridos probados; otras escalas de pantalla; una ROM o un archivo
reales con los que falle la lectura (solo el fallo forzado); uso de procesador;
Linux. Sin revisión independiente. Las formas del emblema quedan en el árbol de trabajo
del responsable y fuera de esta versión: proviene de Recraft (responsable, 1 dic
2026) y **falta comprobar el permiso para distribuirlo**, antes de publicar. La
etiqueta que lo sustituye no se ha visto.

### Multijugador local: tarjetas, sombra, borde y poses (1 dic 2026)

La sesión manual del responsable sobre las tarjetas (su comentario cubre **solo la
presentación visual**) encontró que la sombra ovalada de Link llegaba por debajo
del retrato, hacia *Partida*, y pidió que la franja de color y la tarjeta se vean
como una sola pieza, con las esquinas alineadas y el foco visible, y que la
animación siga el estado del puesto. La copia de prueba de esa sesión no tiene
registro de sesión local, así que desde ella no se arrancó ninguna partida; el
guardado y los ajustes originales no cambiaron.

**Causas.** La media altura de la sombra era mayor que el hueco que quedaba bajo
los pies. La franja de 6 píxeles se dibujaba como una forma propia, que Dear ImGui
redondea con 5 píxeles como mucho, frente a los 14 de la tarjeta.

**Ahora.**

* Los pies quedan sobre el borde inferior del retrato a la media altura de la sombra
  más un margen, y la sombra se recorta al retrato. Para mantener a Link a 4× a
  800×600, el hueco superior y las dos listas cedieron 4 unidades.
* La franja son las 6 unidades superiores de la propia forma redondeada de la
  tarjeta; el contorno de identificación va justo por dentro de esa forma.
* Los dos rótulos de las listas van 3 unidades más arriba: el anillo de foco cruzaba
  su parte baja (ya ocurría antes de este cambio).
* Un puesto que no juega: Link atenuado **en reposo**, de frente. Un puesto en juego
  sin nada que lo mueva: en reposo, a color, con su aviso. Un puesto en juego con el
  teclado o un mando conectado: **caminando**, haya entrada o no. Sustituye al
  comportamiento del 30 nov, en el que todas las tarjetas caminaban. **Cambiado de
  nuevo ese mismo día** (sección siguiente): los dispositivos ya no deciden la pose.
* El reposo es la **primera imagen de la animación 2** de las mismas tablas; el juego
  sigue con un parpadeo, que no se muestra. Mismo lienzo que la caminata (18×25),
  así que no cambian el tamaño ni el sitio.
* Un cambio de dispositivo hecho en la página la vuelve a dibujar enseguida.

**Comprobado (1 dic 2026, Windows, `FSR_LOCAL_IRIS=OFF`; launcher oculto, mandos
físicos ocultos, sin audio, la ROM en su sitio, guardados dentro de la carpeta de
prueba).**

* Compilación; nueve pruebas `fs_`; la imagen inventada cubre ahora el reposo.
* Decodificador del programa sobre la ROM real frente a la memoria de vídeo del juego
  en los volcados anteriores de la sonda: caminata **36 de 36** iguales píxel a
  píxel; reposo igual y en su sitio respecto a la sombra para los cuatro jugadores
  (12 volcados cada uno).
* Imágenes grabadas del launcher a 800×600 y 1920×1080, con las nueve poses de
  caminata y la de reposo: margen mínimo bajo los pies **9 / 28 píxeles**, bajo la
  sombra **4 / 14**; justo debajo del retrato solo el color de la tarjeta.
* Compilación limpia, con guion: solo camina el puesto del teclado; se conecta un
  mando (ese puesto empieza a caminar); el teclado pasa a otro puesto; se quita el
  teclado; el mando se mueve desde su lista. Cada puesto caminó o reposó como arriba.
* Desconexión y botón de identificación mantenido, con un gancho temporal en el
  ejecutor de guiones del launcher (usado también para grabar las imágenes), retirado
  después; el árbol recompilado coincide con el parche de recomp-ui.
* Borde y anillo de foco mirados en capturas: temas oscuro y claro a 800×600, oscuro
  a 1920×1080.

Evidencia: `local/prueba-tarjetas/capturas-visual/` (fuera del repositorio; contiene
imágenes del juego): antes y después del borde, y un clip en el que P2 pasa de
reposo a caminata al conectarle su mando (un mando virtual).

**Sin comprobar:** una persona con esta compilación; mandos físicos; la alternativa
(emblema en la versión local, etiqueta en esta) con la nueva geometría; otras escalas de pantalla; Linux. Sin revisión
independiente. Visto y no cambiado: una lista abierta deja un hueco vacío sobre su
primera entrada (las capturas del 30 nov también lo muestran).

### Multijugador local: la pose sigue al selector de jugadores (1 dic 2026)

Corrección del responsable: la pose sigue solo a **Jugadores**. Todo puesto que
juega camina, aunque su mando esté desconectado o nadie pulse nada; los puestos que
sobran quedan en reposo y atenuados. El aviso sigue diciendo qué jugador necesita un
mando o el teclado, y el icono verde sigue mostrando la entrada. Sustituye a las
poses según dispositivo de la sección anterior; sus demás cambios siguen.

**Comprobado (compilación limpia, con guion, oculto, todos los mandos guardados sin
conectar, sin puesto de teclado):** compilación; nueve pruebas `fs_`; a 800×600 y
1920×1080, el selector en 2, 3, 4, 2, 4 y 3: caminaron exactamente las N primeras
tarjetas, todas al mismo paso, y el resto reposó, también en una captura dos
fotogramas del launcher después de cada clic. Después, con un mando virtual
conectado y un botón pulsado: icono verde en P1 y avisos mantenidos en los puestos
sin dispositivo. Evidencia: `local/prueba-tarjetas/capturas-selector/` (fuera del
repositorio).

**Sin comprobar:** una persona con esta compilación; mandos físicos; el selector
manejado con teclas o mando (solo clics); desenchufar un mando (la pose ya no lee los
dispositivos); otras escalas de pantalla; Linux. Sin revisión independiente.

### Preparar el juego con la ROM del jugador, dentro de Sala (3 dic 2026, prototipo de la opción B)

El paquete de la opción B **no incluye el juego**: `Pedestal.exe` es el launcher sin código generado
(`src/fs_launcher_only.cpp`: `launcher_only()` devuelve true y una tabla de despacho vacía sustituye a
la generada), más herramientas portables (`herramientas/`: `gba_recompile.exe`, un MinGW GCC recortado,
`ninja`) y objetos/bibliotecas hechos de antemano (`previo/`, con `previo/enlace.txt` que nombra lo que
enlaza el programa). El juego, `FourSwordsRecomp.exe`, enlaza los mismos objetos más `src/fs_full_build.cpp`
(`launcher_only()` falso) y el código generado.

Recorrido: Inicio → Multijugador local → Archivos del juego (el selector normal de ROM) → al aceptar la ROM,
**Preparar el juego** (`Section::Prepare` en `src/fs_sala.cpp`). `prepare::Job` (`src/fs_prepare.*`) corre en un
hilo: comprueba archivos y espacio libre (1 GB) → traduce (`gba_recompile`) → compila los archivos generados con
`ninja` (las líneas `[k/N]` dan «n de 34 archivos»; trabajos = núcleos, uno por cada 2,5 GB de RAM) → enlaza en
`FourSwordsRecomp.exe.parcial` → renombra, limpia `generated/` y `obj/` y escribe **`preparado.txt` el último**
(SHA-1 de la ROM, identificador de la compilación, tamaño del ejecutable). Cada herramienta corre en su propio
objeto de trabajo de Windows, así que Cancelar termina todo el árbol; un reintento conserva una traducción
terminada (`generated/.listo`) y deja que `ninja` continúe. El programa se acepta como listo solo si existe la
marca, coincide con la ROM y esta compilación, y el ejecutable tiene el tamaño anotado **y la huella anotada**
(`exe_hash`, un hash de 64 bits de todo el archivo: detecta una copia dañada o sustituida del mismo tamaño, no una
falsificación deliberada; leer 111 MB en cada apertura no se cronometró); una preparación sin terminar no debe dejar
marca nunca (la marca se borra al empezar un trabajo; si no se puede borrar, el trabajo falla). Una marca que no
coincide hace que la página Preparar diga por qué («dañado o sustituido») y prepare de nuevo; borrar `preparado.txt`
lo fuerza. La carpeta de partidas no se toca.

Relevo: al terminar el trabajo el launcher pide su PLAY normal, `main()` ve `Result::handoff`, arranca
`FourSwordsRecomp.exe --open-local` y sale; `--open-local` abre Multijugador local en los primeros fotogramas en
que la ROM recordada es aceptada (sin segundo Inicio ni segunda elección de ROM). Las aperturas siguientes de
`Pedestal.exe` comprueban la marca antes de abrir ventana y arrancan el juego al instante. Mientras prepara,
Volver, Esc y las pestañas se ignoran; solo Cancelar sale (leído del código; no ejercitado en las pruebas).

Una preparación por carpeta: un trabajo sostiene `preparar.lock` (abierto sin compartir, se borra al cerrarse, así
que un fallo no deja nada rancio). Un segundo `Pedestal.exe` en la misma carpeta muestra «Ya hay una preparación en
curso en esta carpeta» con *Comprobar de nuevo* y no toca la carpeta. Cerrar la ventana mientras prepara termina
las herramientas con ella (objetos de trabajo) y no toca las partidas; la siguiente apertura muestra Preparar y continúa.

El juego en línea no es accesible desde `Pedestal.exe`: la tarjeta Netplay muestra «Muy pronto» (`kOnlineOffered`,
`src/fs_modes.h`), las vistas de netplay redirigen al Inicio, el botón En línea de la pantalla de partidas está
desactivado y `main()` rechaza cualquier opción `--netplay-*` en el programa solo-launcher (código de salida 2).

Las rutas con caracteres no ASCII necesitan el manifiesto UTF-8 de recomp-ui (`recomp-ui/windows/recomp_utf8.manifest`,
que CMake incrusta). La línea de enlace propia del paquete (`tools/package_pedestal.sh` y el enlace del jugador mediante
`previo/enlace.txt`) lo había dejado fuera: una carpeta como «Prueba de Jesús» abortaba al arrancar con
`std::filesystem ... Illegal byte sequence`; el script ahora lo compila con `windres` en `previo/obj/manifest.obj`, y
`main()` halla su propia carpeta solo con `GetModuleFileNameW`.

El paquete se reproduce desde el repositorio con `tools/package_pedestal.sh <build> <generated> <salida>` (textos y
licencias en `packaging/pedestal/`; la carpeta generated solo se lee para saber qué cabeceras de MinGW necesita el
compilador, y nada derivado de la ROM entra en el ZIP). Las piezas de GCC/binutils/MinGW-w64 vienen sin cambios de los
paquetes de MSYS2; sus textos de licencia están en `licenses/tools-msys2/`; **esos textos y las condiciones de
redistribución no los ha revisado un abogado ni se han vuelto a comprobar** (véase PROGRESS).

Sin ventana de consola (3 dic 2026): `Pedestal.exe` y el juego enlazado en el PC del jugador usan el subsistema gráfico
(`-mwindows` en `LIBS` de `tools/package_pedestal.sh`, y por tanto en `previo/enlace.txt`); las herramientas ya corrían con
`CREATE_NO_WINDOW` y el relevo arranca un programa gráfico. Causa hallada en el paquete anterior: un `Pedestal.exe` de
subsistema de consola abría una ventana de consola al hacer doble clic (`conhost.exe` y una ventana de consola bajo él).
Consecuencia: lo que los programas escriben en stdout/stderr solo se ve si se redirige la salida; `preparar.log`,
`fsr_local_last.log` y las páginas de Sala no se ven afectados. La compilación de desarrollo (CMake) conserva su consola.

Comprobado el 3 dic 2026: véase `PROGRESS.md` (misma fecha), que lista lo comprobado y lo no comprobado. Abierto: una persona ante el diálogo nativo, un
Windows limpio, PC lentos, disco lleno y carpetas de solo lectura. Estado: prototipo sin
publicar; el ZIP y sus carpetas de prueba están en `local/limpia/protoB/` (fuera del repositorio).

### Candidato de distribución de la opción B: qué lleva el ZIP, qué se crea después, licencias (3 dic 2026)

Comprobado en el candidato construido desde la copia limpia `local/limpia/c1/` (`build2` + `generated`) con
`tools/package_pedestal.sh`; el ZIP aprobado `def6` quedó intacto como referencia.

**¿Hay en el ZIP algo hecho a partir de la ROM? Comprobado: no.**
- El ZIP no lleva carpeta `generated/`, ni `recompiled_*.cpp`, ni `dispatch_table`, ni fuente de mapa de símbolos, ni
  `FourSwordsRecomp.exe`; `Pedestal.exe` enlaza una tabla de despacho vacía (`src/fs_launcher_only.cpp`).
- Los objetos y bibliotecas de `previo/` se compilan con las fuentes de este repositorio y de GBARecomp: `fs_boot`,
  `fs_save`, `fs_wide`, `fs_bios`, `main`, `fs_sysinfo`, `fs_full_build`, `fs_local`, `fs_pads`, `fs_prefs`, `fs_pause`, las
  bibliotecas `libgbarecomp_*`, `libgame_launcher_ui`, `librecomp_*`, `libretcomm_rbengine` y el manifiesto UTF-8. Ninguno
  lee la ROM al compilarse. `fs_bios` lleva la BIOS sustituta MIT (`third_party/cultofgba_bios`), no la de Nintendo.
- Escaneo de bytes: 1.883 ventanas de 48 bytes tomadas de la ROM (se descartan las de poca variedad), buscadas en cada
  archivo de una extracción limpia del ZIP: **0 coincidencias**. El mismo escáner halla 381 de 381 ventanas al
  ejecutarlo sobre la propia ROM (así que detecta). **Límite:** halla series literales de bytes de la ROM, no texto
  derivado de ellos (un desensamblado, una tabla de direcciones construida desde la ROM); ese caso se descarta leyendo la
  lista de contenido de arriba, no con el escaneo.
- Metadatos que sí se envían: `datos/game.toml` y `datos/symbols/*` (nombres y direcciones del juego, entrada del
  traductor; no contienen bytes de la ROM). Describen la estructura del juego, y si es aceptable publicarlos **no está
  decidido** (PROGRESS).

**Qué se produce solo después de que el jugador elija su archivo** (`prepare::Job`, en la carpeta del programa): `rom.cfg`
(la ruta de la ROM), `generated/` (C++ traducido, 34 archivos; se borra al terminar), `obj/` (se borra),
`FourSwordsRecomp.exe` (con el código generado compilado), `preparado.txt`, `preparar.lock` (mientras corre),
`preparar.log`/`preparar-*.log`, y más tarde las partidas (`saves/`), ajustes y registros de sesión. La ROM se lee en su
sitio y nunca se copia.

**Herramientas enviadas, con los paquetes exactos.** `tools/msys2_inventory.sh` pregunta a pacman qué paquete es dueño de
cada archivo enviado (`pacman -Qo`) y escribe `licenses/TOOLS-PACKAGES.txt` (paquete, versión, licencia según el registro,
integridad de `pacman -Qkk`, archivos enviados, paquete fuente). Resultado: 19 paquetes de MSYS2 (`mingw-w64-x86_64-`:
SDL2 2.32.10-1, binutils 2.47-3, crt, headers y winpthreads/libwinpthread 14.0.0.r426.g4564ee4b5-1, gcc/libgcc/libstdc++
16.2.0-4, gettext-runtime 1.0-1, gmp 6.3.0-2, isl 0.28-1, libiconv 1.19-1, mpc 1.4.1-1, mpfr 4.2.2-3, ninja 1.13.2-1,
windows-default-manifest 20260815-1, zlib 1.3.2-2, zstd 1.5.7-2); todos dan 0 archivos alterados, es decir, los archivos
enviados son los del paquete. Fuentes: 16 paquetes fuente de MSYS2 (`https://repo.msys2.org/mingw/sources/`; PKGBUILD,
parches y tarball original) se descargan y se comprueban contra sus firmas con `tools/fetch_msys2_sources.sh`; se publican
**junto al** ZIP (`fuentes-correspondientes/`, con `SHA256SUMS.txt` y `SIGNATURES.txt`), no dentro. `SOURCE-OFFER.txt` (en el ZIP)
dice dónde están y lleva una oferta escrita de tres años.
Textos de licencia: solo se copian de MSYS2 las carpetas de los paquetes enviados (`licenses/tools-msys2/`; antes entraba
toda la carpeta de licencias de MSYS2, 55 carpetas). MSYS2 no incluye texto para GMP, MPFR, MPC ni ISL: se tomaron de los
tarballs originales (`packaging/pedestal/licenses/tools-extra/`, con un README que dice de dónde sale cada archivo).
`windows-default-manifest` consta como `custom:Public Domain` y no tiene texto que enviar.
**No comprobado:** que el campo de licencia de MSYS2 sea completo para cada paquete (es su propio registro, no una
auditoría de cada archivo); que la redacción de la oferta escrita baste; cualquier revisión legal. El contacto del editor
y la dirección del repositorio en `SOURCE-OFFER.txt` son marcadores por rellenar antes de publicar.

**Imágenes.** El launcher tolera una imagen ausente (el id 0 no dibuja nada). `brand_mark`, `pad_gba` y
`verdict_ok/warn/bad/none` (.tga) se quitaron del candidato: en una comparación de píxeles de las páginas de Pedestal
(páginas estáticas, con y sin rom.cfg, con y sin los seis archivos) **0 píxeles difieren**; Sala dibuja su propio logo.
En el propio candidato (primer uso
hasta el relevo, 116 s; segunda apertura; páginas Jugar, Archivos del juego y Ajustes del juego miradas; Controles y Mods
capturadas pero no inspeccionadas) no falta nada a simple vista. No se comparó píxel a píxel con `def6` en el juego completo. `flags.png` se queda (se usa).
La foto original de `pad_gba` se identificó y coincide (PROGRESS), pero el paquete ya no la necesita.

#### Cierre del candidato (`cand2`, 4 dic 2026)

**Metadatos del juego (`datos/game.toml`, `datos/symbols/*`).** De dónde salen, según el historial de este repositorio:
`game.toml` (269 líneas) está escrito a mano y creció con los hitos (primer commit 22 oct 2026, «scaffold on GBARecomp»):
hashes de identidad, tipo de guardado, tablas de salto declaradas a mano, copias de código y puntos de entrada hallados al
ejecutar el juego (cada dirección «verificada contra el volcado del jugador», como dice su cabecera). Sus nombres son
etiquetas propias del proyecto más los nombres estándar de la comunidad del controlador de sonido de GBA (`m4aSoundMain`,
`SoundMain`, `MPlayMain`, `SoundMainRAM`); no consta que se copiara código de descompilaciones (no se auditó línea a línea; CLAUDE.md permite importar solo
nombres y direcciones; no existe `imported_symbols.tsv`, el traductor informa «loaded 0 seed symbols»). `AZLE_symbols.toml` (420
líneas, 52 notas) lo escribe `tools/audit_jump_tables.py` a partir del informe del propio traductor;
`AZLE_data_pointers.toml` (5.428 líneas, unas 1.350 entradas) lo escribe `tools/scan_code_pointers.ps1` escaneando la ROM
en busca de punteros Thumb. Ambos contienen **solo direcciones y modos, ningún byte de la ROM** (el escaneo de bytes
coincide). **Qué recibe `gba_recompile`:** el paquete le pasa los tres archivos (`src/fs_prepare.cpp`), y son la configuración con la
que se preparó y probó el juego. El traductor también produce salida con configuraciones parciales, pero distinta. Medido con
la ROM real y el traductor del paquete: `game.toml` solo descubre 486.689 funciones (datos decodificados como código ARM),
escribe 605 MB de C++ y llegó a 7 GB de RAM; con `AZLE_symbols.toml`, 33.971 funciones (329 MB); con ambos, 47.198 (447 MB),
la configuración con que se compila el juego (las parciales no se jugaron). **Decisión (mantenedor, 4 dic 2026):** los tres
archivos se quedan en el candidato. Describen la estructura del juego de Nintendo; aquí no se da opinión legal. La parte
derivada de la ROM es la lista de direcciones hallada por escaneo; el resto es trabajo propio.

**Paquetes binarios y fuente.** Los 19 paquetes binarios salen de 16 paquetes fuente (gcc construye `gcc`, `libgcc` y
`libstdc++`; winpthreads construye `winpthreads` y `libwinpthread`; gettext construye `gettext-runtime`): tabla en
`packaging/pedestal/SOURCES-README.txt`. Abriendo cada archivo (leído con `.SRCINFO`): están los 75 archivos que lista
cada receta (PKGBUILD, parches, tarballs originales y firmas); en `crt`, `headers` y `winpthreads` la receta descarga un
commit de git y el paquete lleva el repositorio entero (el commit `4564ee4b5` se halló dentro); `windows-default-manifest`
lleva su generador `genrc.py`. No falta nada de lo que las recetas descargan; las URL del PKGBUILD solo dicen de dónde
salieron los archivos. **No comprobado:** que los tarballs originales coincidan con las sumas de cada PKGBUILD (se
verificaron las firmas de los paquetes fuente, no cada suma interna) ni que las recetas reconstruyan los binarios bit a bit
(no se intentó). `tools/package_sources.sh` construye `Pedestal-fuentes-win64.zip` (los 16 paquetes fuente y sus firmas,
`SHA256SUMS.txt`, `SIGNATURES.txt`, `SOURCES-README.txt`, el inventario; 328 MB), comprueba que la carpeta tenga
exactamente los paquetes del inventario y repite las sumas tras extraer.

**Modalidad de publicación.** El ZIP y el archivo de fuentes lado a lado en la misma release; `SOURCE-OFFER.txt` apunta al
archivo de fuentes, a MSYS2, al repositorio público (https://github.com/Jyhsus/FourSwordsRecomp, responde HTTP 200 sin
iniciar sesión, 4 dic 2026; puede no tener aún el commit de esta compilación) y a su página de issues; no se escribe ningún
contacto personal. Decisión (mantenedor, 4 dic 2026): opción A, los dos ZIP juntos en la misma release con sus hashes y las instrucciones de
descarga; la oferta escrita de tres años **no está en el ZIP** (borrador en `packaging/pedestal/WRITTEN-OFFER-DRAFT.md`).
El push y la publicación siguen pendientes de autorización del mantenedor. Textos externos:
`packaging/pedestal/DOWNLOAD.md` / `DESCARGA.es.md` (con los dos SHA-256).

**Última prueba (`cand2`, ZIP final).** Extracción limpia; primer uso hasta el relevo 112,5 s; segunda apertura; sesión local
de dos jugadores con dos invitados desde el juego preparado: los dos en modo 9 (la sala de enlace) hasta el fotograma 1.200,
0 bloqueos en los primeros 600 (audio ficticio, sin mando, teclado para el jugador 1). Página Controles vista (teclado y lista
de asignaciones); Mods muestra el aviso «Mods en desarrollo» (según el diseño). Una captura anterior de Controles era errónea
(el aviso de Mods la tapaba) y se repitió. No repetido en `cand2`: dos instancias, ejecutable dañado, cancelar, un PC limpio.
