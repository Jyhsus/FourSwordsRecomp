# FourSwordsRecomp - Pedestal (alfa de Windows de 64 bits)

**Solo uso no comercial** (PolyForm Noncommercial 1.0.0). Proyecto no oficial de aficionados; no lo hace, avala ni da soporte Nintendo ni Capcom.

## Qué descargas

Esta release tiene dos archivos. Descarga los dos si quieres todo; para jugar solo hace falta el primero.

| Archivo | Qué es | SHA-256 |
|---|---|---|
| `Pedestal-win64.zip` | El launcher y las herramientas que crean el juego en tu PC. **No lleva el juego**: ni ROM, ni BIOS de Nintendo, ni código generado a partir del juego, ni imágenes ni sonido del juego. | `81958eaab6df0429f1009d15a340cc37cc93213bccdc36648f713517e969900e` |
| `Pedestal-fuentes-win64.zip` | El código fuente correspondiente (recetas de compilación, parches y código original) de las herramientas libres del primer ZIP: 16 paquetes fuente de MSYS2 firmados, con `SHA256SUMS.txt`, `SIGNATURES.txt` y `SOURCES-README.txt`. Unos 328 MB; no lo necesitas para jugar. | `e52ede86175a6bb6fb4b99f638796859c2768d5eff6d6c16f8e826260f1ab4b1` |

## Qué necesitas

- Windows 10 u 11 de 64 bits. Unos 1 GB libres mientras se crea el juego (quedan unos 200 MB).
- **Tu propia copia** de la ROM USA del cartucho *The Legend of Zelda: A Link to the Past & Four Swords* (código `AZLE`, `.gba` sin comprimir, SHA-1 `a272055abbbf6c26b0cd54c87395d01699589161`). Aquí no se da ni se dará. No hace falta ningún archivo de BIOS.

## Cómo usarlo

1. Extrae todo el ZIP en una carpeta vacía donde puedas escribir (no «Archivos de programa»).
2. Haz doble clic en `Pedestal.exe`. Windows puede avisar de que el programa no está firmado: esta alfa no lleva firma de código.
3. Inicio -> Juego local -> «Archivos del juego» -> «Elegir ROM...» -> «Preparar el juego». La primera vez tarda unos minutos (de 2 a 6). Después el juego abre al instante.

Lee `LEEME-PRIMERO.txt` dentro del ZIP (inglés: `READ-ME-FIRST.txt`): explica dónde están tus partidas y cómo copiarlas.

## Licencias y código fuente

El programa es PolyForm Noncommercial. El ZIP lleva también software libre de MSYS2 (GCC 16.2.0, binutils 2.47, MinGW-w64, GMP, MPFR, MPC, ISL, zlib, zstd, libiconv, ninja, SDL2 y otros), sin modificar. `licenses/TOOLS-PACKAGES.txt` nombra cada paquete y versión, `licenses/` tiene los textos de licencia y `SOURCE-OFFER.txt` dice dónde está el código: en `Pedestal-fuentes-win64.zip` de esta misma release y en https://repo.msys2.org/mingw/sources/ . Código de este proyecto: https://github.com/Jyhsus/FourSwordsRecomp (preguntas: abre un issue allí).

## Límites conocidos de esta alfa

Solo juego local (2 a 4 jugadores en un PC); el juego en línea no se ofrece. Aún sin probar en un PC sin herramientas de desarrollo, con todos los antivirus, en PC lentos ni con el disco lleno. Espera asperezas.
