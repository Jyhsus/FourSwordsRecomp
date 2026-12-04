# Parches locales a los submódulos

*English version: [README.md](README.md)*

Los cambios del motor van en [GBARecomp](https://github.com/mstan/gbarecomp).
Hasta que se aceptan allí, viven aquí como parche, redactado como un pull
request para upstream (asunto, descripción y diff), y se aplican al árbol de
trabajo del submódulo. El puntero del submódulo sigue en un commit de
upstream, así que los clones funcionan.

Aplícalos después de clonar o de actualizar el submódulo:

```sh
git -C gbarecomp apply ../patches/gbarecomp/0001-runtime-request-quit.patch
git -C gbarecomp apply ../patches/gbarecomp/0002-link-hub-transfer-time-override.patch
git -C gbarecomp apply ../patches/gbarecomp/0003-host-window-gamepad-switch.patch
git -C gbarecomp apply ../patches/gbarecomp/0005-ppu-wide-candidate-init.patch
git -C gbarecomp apply ../patches/gbarecomp/0006-ppu-wide-bg-tile-rows.patch
git -C gbarecomp apply ../patches/gbarecomp/0007-host-window-host-ui.patch
git -C gbarecomp apply ../patches/gbarecomp/0008-runtime-builtin-bios.patch
git -C recomp-ui apply ../patches/recomp-ui/0001-launcher-host-ui.patch
git -C recomp-ui apply ../patches/recomp-ui/0002-launcher-gl-init-check.patch
```

El parche del launcher es el mismo tipo de archivo para
[recomp-ui](https://github.com/mstan/recomp-ui): tampoco hagas commits dentro
de `recomp-ui`, y es normal que `git status` muestre `m recomp-ui`.

El número 0004 no está en este repositorio (un parche local, sin publicar).

0006 depende de 0005: aplícalo después de 0005. Se escribió y midió sobre él,
y CMake lo comprueba después de la comprobación de 0005, así que un árbol sin
0005 se detiene ahí. Como texto también se aplica sin 0005, cosa que no se ha
compilado ni probado. Se midió con el parche 0004, sin publicar, también
aplicado; este archivo conserva una línea de contexto para aplicarse sin él. La
pila de este repositorio (0001–0003, 0005, 0006) se compiló y comprobó el 27
nov 2026, sin medir tiempos (docs/DESIGN.es.md §10).

0007 está escrito sobre 0003: aplícalo después de 0003 y quítalo antes de
quitar 0003. 0008 está escrito sobre 0001–0007: aplícalo el último. Con el
parche 0004, sin publicar, también aplicado, los siete parches se aplicaron en
orden a una copia limpia de las fuentes fijadas del motor el 28 nov 2026 y
coincidieron con el árbol en uso, y los ocho hicieron lo mismo el 30 nov 2026. La pila tal como se publica aquí,
sin el 0004 (0001–0003, 0005–0008 y recomp-ui 0001), se aplicó a un clon limpio
en las revisiones fijadas el 2 dic 2026; compilaron las fuentes propias del
programa y las pruebas fs_*, y las 8 pruebas fs_* pasaron. El ejecutable
completo no se enlazó en esa copia.

CMake se detiene con un mensaje si falta un parche necesario. No hagas commits
dentro de `gbarecomp`; es normal que `git status` muestre `m gbarecomp` (el paso
de la BIOS también cambia un archivo allí).

| Parche | Motivo | Upstream |
|---|---|---|
| `gbarecomp/0001-runtime-request-quit.patch` | `gbarecomp::request_quit()` termina `run_game()` de forma limpia desde un hook, para que salir de Four Swords vuelva al launcher con la partida guardada en disco (docs/DESIGN.es.md §8.1) | PR pendiente |
| `gbarecomp/0002-link-hub-transfer-time-override.patch` | `GbaLinkHub::set_multiplayer_transfer_cycles()` permite a un juego acortar una transferencia por cable; Four Swords usa 5.243 ciclos con 2-4 GBAs, o el saludo del lobby nunca termina (docs/DESIGN.es.md §9-10) | PR pendiente |
| `gbarecomp/0003-host-window-gamepad-switch.patch` | `HostWindow::set_gamepad_enabled()` apaga el mando propio de la ventana, para que el multijugador local dé a cada jugador su mando y ningún dispositivo mueva a dos jugadores (docs/DESIGN.es.md §10) | PR pendiente |
| `gbarecomp/0005-ppu-wide-candidate-init.patch` | El compositor ampliado inicializa solo las columnas que usa, en lugar de dos matrices de 1280 elementos en cada línea; mismos píxeles y menos CPU en cualquier vista ampliada. Escrito y medido con el parche 0004, sin publicar, también aplicado; la pila sin él se compiló y comprobó el 27 nov 2026, sin medir tiempos | Sin enviar. 26 nov 2026: salida idéntica en 20.000 estados aleatorios y en juego; cerca de 0,9–1,1 ms menos por frame con cuatro vistas 16:9 (docs/DESIGN.es.md §10) |
| `gbarecomp/0006-ppu-wide-bg-tile-rows.patch` | En las 240 columnas nativas de un fondo que ningún proveedor de coordenadas cubre, el compositor ampliado lee cada entrada de mapa y cada fila de tile una sola vez y salta las filas transparentes, en lugar de repetir la búsqueda en cada píxel; mismos píxeles, mismas llamadas a los proveedores y menos CPU en cualquier vista ampliada | Sin enviar. Aceptado por el responsable el 27 nov 2026 dentro de las condiciones probadas. 27 nov 2026: salida idéntica en 6.052 escenas construidas, 20.000 estados aleatorios y repeticiones; cerca de 1,7–2,0 ms menos por frame en juego y menú con cuatro vistas 16:9; p99 sin medir; tiempos de un árbol con el 0004 sin publicar (docs/DESIGN.es.md §10) |
| `gbarecomp/0007-host-window-host-ui.patch` | `HostWindow::set_host_ui()` permite a un juego recibir antes los eventos de la ventana y dibujar sobre la imagen, y `set_screen_model()` cambia el color de pantalla de una ventana abierta; lo usa el menú de pausa del juego local, que además evita que Esc termine la sesión (docs/DESIGN.es.md §12). Sin una interfaz registrada no cambia nada | Sin enviar (28 nov 2026) |
| `gbarecomp/0008-runtime-builtin-bios.patch` | `RunOptions::builtin_bios` permite que un juego incorpore al programa una BIOS de sustitución con licencia libre: no se pide, lee ni recuerda ningún archivo de BIOS, el launcher no muestra la fila de BIOS y el juego local acepta la imagen (docs/DESIGN.md §8.2). Sin él nada cambia; el ejecutor en línea no se modifica | Sin enviar (30 nov 2026) |
| `recomp-ui/0001-launcher-host-ui.patch` | `launcher_backend_set_host_ui()` permite a un juego dibujar la cabecera, las páginas y el pie del launcher, fijar su tema y sus fuentes, y arrancar la partida con las comprobaciones del propio botón PLAY; `launcher_backend_browse_rom()` (30 nov 2026) abre el selector de ROM original desde un botón del juego; la usan las páginas Sala (docs/DESIGN.es.md §12). Además, dos ganchos de prueba: las teclas de guion llegan al backend SDL2, y un mando virtual, que puede declarar los identificadores USB de un fabricante. Un juego que no se registre conserva el launcher original | Sin enviar (27 nov 2026) |
| `recomp-ui/0002-launcher-gl-init-check.patch` | El launcher ignoraba el valor que devuelve `ImGui_ImplOpenGL3_Init()`: en una ventana sin OpenGL 3 (sin controlador, una máquina virtual) la siguiente carga de textura se cerraba con `0xC0000005`. Ahora el fallo se registra con el renderizador y la versión, se avisa al anfitrión con el nuevo callback `LauncherHostUi.gl_failed` (sin él, un cuadro de mensaje simple en inglés), el launcher se cierra antes de cargar ninguna textura y `launcher_backend_gl_failed()` dice al anfitrión que salga con un código de error. Se aplica después del 0001 (3 dic 2026; comprobado en Windows Sandbox, PROGRESS) | Sin enviar (3 dic 2026) |

Cuando upstream acepte un parche, actualiza el submódulo a una versión que lo
incluya y borra el archivo del parche, su fila aquí y la comprobación de CMake.
