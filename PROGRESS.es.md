# Progreso

*English version: [PROGRESS.md](PROGRESS.md)*

Hitos, trabajo pendiente, problemas conocidos y resultados sin verificar. Enlaza
con la evidencia de [docs/DESIGN.es.md](docs/DESIGN.es.md) y no la repite. Rama,
commits y tags: consulta Git. Última revisión: 27 nov 2026.

## Hitos

| Hito | Estado | Detalle |
|---|---|---|
| M1 — arranque hasta la selección de archivo | ✅ | DESIGN §1 |
| M2 — arranque directo en Four Swords, lobby estable con una GBA (fotograma 40000) | ✅ falta la opción en el launcher (`FSR_STOCK_MENU=1` muestra la pantalla original) | DESIGN §2 |
| Antes de M3, DESIGN §8 en orden: 8.1 guardado en 3 ranuras | ✅ (modelo de guardado, `--slot`, pantalla de archivos del launcher, salir al launcher) | DESIGN §8.1 |
| 8.2 el jugador no necesita BIOS (HLE) | 📋 | DESIGN §8.2 |
| 8.3 interfaz al estilo Ship of Harkinian | 📋 | DESIGN §8.3 |
| M3 — dos GBA en un mismo cable | ✅ en un proceso; falta la vía netplay (2 procesos / launcher) | DESIGN §9 |
| Multijugador local en pantalla dividida, 2–4 jugadores | ✅ | DESIGN §10, [PLAYTEST](docs/PLAYTEST.es.md) |
| Pantalla panorámica 16:9 | 🔬 experimental, opcional | DESIGN §11 |
| M4 — un jugador al estilo Anniversary | 📋 | DESIGN §3 |
| M5 — online 2 jugadores, luego 3–4 | 📋 | DESIGN §4 |
| M6 — investigación del contenido Anniversary | 🔬 puede ser imposible | DESIGN §5 |

## Pendiente

- Enviar el parche `request_quit()` a upstream; los otros dos parches locales también dicen «PR pending» ([patches/README.es.md](patches/README.es.md)). Comprobar la salida real con dos GBA (DESIGN §8.1).
- Causa raíz de la diferencia de tiempo del cable (ajuste de 5.243 ciclos, parche 0002) y la misma comprobación con netplay real (DESIGN §9).
- El juego online nunca escribe el `.sav` del jugador (runner upstream); el progreso hecho online se pierde (DESIGN §10).
- Los botones del mando son fijos, según la disposición estándar de SDL. La página Local conserva el mando de cada jugador entre ejecuciones por posición, no por aparato (DESIGN §10).
- Iris de entrada de área en 16:9: los márgenes se abren fila a fila; alternativas sin elegir (DESIGN §11).
- Siguiente tarea (responsable, 26 nov 2026): rendimiento con cuatro jugadores (DESIGN §10, §11). Primera optimización hecha y medida el mismo día (parche 0005, cerca de 1 ms menos por frame en 16:9; DESIGN §10); 16:9 sigue a unos 2,3 ms de la velocidad completa. p99, picos y parones comparados el 27 nov 2026: nada empeora (DESIGN §10). Segunda optimización (parche 0006) hecha, medida y aceptada por el responsable el 27 nov 2026 (criterios acordados, solo en las condiciones probadas): cerca de 1,7 ms menos en juego en 16:9 y 2,0 en el menú, criterio de ahorro cumplido; 16:9 sigue a unos 1,4 ms de la velocidad completa en juego; p99 sin medir (DESIGN §10). Pendiente: el efecto de Parsec y de la grabación, y cualquier otra optimización (cada una necesita la aprobación del responsable).
- Panorámico: un sprite de 64 píxeles de ancho puede aparecer tarde por la izquierda; se desconoce si el juego crea o elimina objetos por distancia dentro de los márgenes (DESIGN §11).

## Problemas conocidos

- La salida que algunos probadores tuvieron con cuatro jugadores no se ha reproducido ni arreglado (DESIGN §10; evidencia en [PLAYTEST](docs/PLAYTEST.es.md) §6).
- Cuatro jugadores en 16:9 no mantienen la velocidad completa en la máquina de desarrollo (tabla de DESIGN §10).
- La cobertura estática de los caminos de Four Swords no está completa: las sesiones enlazadas no tienen respaldo del intérprete y un probador encontró una entrada ausente (`0x08009A08`); no está demostrado que no queden otras (DESIGN §10).
- Colores deslavados y sprites parpadeantes comunicados por un probador: no reproducidos, sin comparación con una referencia. El valor por defecto de `game.toml` es `screen = "raw"` desde el 16 nov 2026 (era `"frontlit"`); no se ha demostrado que sea la causa (DESIGN §10).
- Problemas del motor (upstream) vistos: overlays gcc del self-heal que fallan (`g_runtime_resume_pc`), `terminate called without an active exception` al final de ejecuciones con ventana y `--frames`, y el buscador de tablas de salto que las sobredimensiona ([skill debug-project](.claude/skills/debug-project/SKILL.md), DESIGN §2).
- Prioridad de argumentos en la página Local (25 nov 2026): un intento manual de `--local-scale fit` sobre un `integer` guardado se dio por fallido; la repetición con el mismo ejecutable fue correcta. No reproducido, causa desconocida (DESIGN §10).
- El programa aborta al arrancar si su carpeta tiene caracteres no ASCII (`std::filesystem_error`, «Cannot convert character sequence»; 25 nov 2026). Visto con una carpeta con «ñ», con `--no-window` y con `--local`, en la compilación de `792d4da` y en la actual. No se ha localizado la llamada que falla ni se ha probado el arranque con launcher. `src/main.cpp` también construye una ruta desde `argv[0]` (archivo de ajustes), así que el arreglo debe cubrirla; esa línea añade otro punto de fallo, sin regresión observada. Pistas de la revisión, sin verificar: la llamada que falla puede estar en `gbarecomp/src/runtime/asset_picker.cpp` (hacia la línea 29), el arranque con launcher probablemente falle también, y `SDL_GetBasePath()` (UTF-8) podría sustituir a `argv[0]` en `src/main.cpp`.

## Sin verificar

- La fusión en el `.sav` de escrituras reales de EEPROM: ninguna ejecución automática hizo que el juego escribiera su EEPROM, ni tras un jefe (DESIGN §10, [PLAYTEST](docs/PLAYTEST.es.md) §3 F).
- Mandos reales: orden entre varios, dos del mismo modelo, uno guardado ausente, marca «pulsado». Con un mando de Xbox 360 (25 nov 2026, manual) fueron correctas la detección, la desconexión y la conexión tardía; antes no se había conectado ninguno en la máquina de desarrollo (DESIGN §10).
- Una partida real de cuatro personas, y el flujo con ventana con jugadores en archivos guardados: launcher → archivos → Multijugador → Local se recorrió el 25 nov 2026 con dos invitados (DESIGN §10).
- Ajustes de la página Local conservados entre ejecuciones: las pruebas manuales fueron correctas el 25 nov 2026 (sobre la prioridad de argumentos, ver Problemas conocidos). Sin comprobar: las posiciones con varios mandos, un reinicio del equipo, `--local-keyboard` y `--local-view` en el flujo del launcher; ninguna prueba cubre la conexión en `src/main.cpp` ni que un archivo anterior sobreviva a una escritura fallida. Los límites vistos en la revisión, sin ejecutar, están en DESIGN §10.
- La explicación del orden de mandos de los probadores (orden de dispositivos distinto de las luces de jugador) es la causa probable, no confirmada (DESIGN §10).
- Panorámico: un combate contra jefe, una fase terminada jugando, un HUD con más corazones o más rupias, juego con personas, máquinas más lentas; no se ha visto el mensaje «P1 is down!» (DESIGN §11).
- Parche 0005 (27 nov 2026): los frames lentos aislados de pasadas sueltas no están explicados, en ambas compilaciones (el mayor 35,9 ms en la anterior y 34,0 ms en la nueva); no está explicada la media 0,15-0,29 ms mayor en 3:2 entre las compilaciones instrumentadas (no apareció entre los ejecutables normales el 26 nov); los tiempos y las comprobaciones en juego salen de un árbol con el parche 0004 del motor, sin publicar, también aplicado; la pila confirmada, sin él, se compiló y comprobó el 27 nov 2026 (pruebas, escenas, estados aleatorios, repeticiones sin ventana), sin medir tiempos ni ejecutarla con ventana; Parsec y la grabación sin medir (DESIGN §10).
- Parche 0006 (27 nov 2026): p99 y tiempos en 3:2 sin medir; sin cubrir la ruta de alta resolución, un fondo ajeno, jefes y otras fases en juego, Parsec y grabación; las capturas a pantalla completa muestran el frame entregado a la ventana, no la salida del monitor; pasadas nuevas sueltas llegaron a 30,4 y 27,8 ms en juego en fase y a 54,3 ms en los frames 1-600, por encima de cualquier pasada 0005 en esos tramos, sin explicar; los tiempos y las comprobaciones en juego salen de un árbol con 0001–0005, incluido el 0004 sin publicar; la pila confirmada, sin él, se compiló y comprobó el 27 nov 2026, sin medir tiempos ni ejecutarla con ventana; las correcciones de las herramientas de prueba no tuvieron revisión independiente (DESIGN §10).
- El hash del estado de sesión difiere entre las vistas 3:2 y 16:9, también antes del parche 0005; la causa probable (el estado guardado incluye la imagen de cada GBA, que en 16:9 no se dibuja) no está confirmada (26 nov 2026).
- El parpadeo de la sombra de Link en un monitor de 144 Hz y los modos de escritorio de 60/120 Hz: sin probar (DESIGN §10, [PLAYTEST](docs/PLAYTEST.es.md) §7).

## Discrepancias conservadas (sin resolver)

Los valores son los que cada documento da, con su fecha. Ninguno se ha vuelto a medir para decidir entre ellos.

- Funciones generadas: 1.537 y 32 fragmentos (README, receta de compilación, 22 oct 2026) frente a unas 33.000 / 33.465 (DESIGN §2) frente a unas 47.150 (DESIGN §9) y 47.077 entradas Thumb (DESIGN §10).
- Memoria de `aot_scan`: unos 20 GB, ~490k funciones (CLAUDE.md anterior) frente a «más de 6 GB» (DESIGN §1).
- Tiempo de regeneración: ~1 min (CLAUDE.md anterior, DESIGN §2) frente a ~2 min (README).
- Rendimiento con cuatro GBA en la máquina de desarrollo: ~11 ms en 3:2 y ~14 ms en 16:9 (CLAUDE.md anterior) frente a 11,88 y 15,68 ms (tabla de DESIGN §10) frente a 12,0 y 15,2 ms (DESIGN §11, probe sin ventana).
- Cuatro jugadores en 16:9: 17,89 ms, en torno al 93 % de la velocidad (tabla y texto de DESIGN §10, sin fecha, guiones de recorrido) frente a 20,20 ms en juego en fase antes del parche 0005 y 19,07 ms después (DESIGN §10, 26 nov 2026, otro guion). El mismo ejecutable 0005 y guion midieron 19,79 ms el 27 nov 2026 (18,12 ms con 0006, DESIGN §10).
- La tabla *Status* del README sigue mostrando M3 como planificado (📋) y 1.537 funciones, mientras DESIGN §9 registra M3 como hecho (23 oct 2026).
- Los pasos de Windows del README mencionan «~2 min» y VS 2022/2026; la receta anterior se verificó solo con VS 2026.
- DESIGN en inglés y en español difieren en longitud (1.104 frente a 1.175 líneas); no se ha comprobado su equivalencia.
