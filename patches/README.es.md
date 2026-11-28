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
```

El número 0004 no está en este repositorio (un parche local, sin publicar).

0006 depende de 0005: aplícalo después de 0005. Se escribió y midió sobre él,
y CMake lo comprueba después de la comprobación de 0005, así que un árbol sin
0005 se detiene ahí. Como texto también se aplica sin 0005, cosa que no se ha
compilado ni probado. Se midió con el parche 0004, sin publicar, también
aplicado; este archivo conserva una línea de contexto para aplicarse sin él. La
pila de este repositorio (0001–0003, 0005, 0006) se compiló y comprobó el 27
nov 2026, sin medir tiempos (docs/DESIGN.es.md §10).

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

Cuando upstream acepte un parche, actualiza el submódulo a una versión que lo
incluya y borra el archivo del parche, su fila aquí y la comprobación de CMake.
