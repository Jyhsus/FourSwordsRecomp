Corresponding source of the MSYS2 tools in Pedestal-win64.zip / Fuentes correspondientes de las herramientas de MSYS2
=====================================================================================================================

ENGLISH. This archive holds, for the 19 MSYS2 binary packages whose files are in Pedestal-win64.zip (listed with their
versions, licences and integrity checks in the ZIP's licenses\TOOLS-PACKAGES.txt), the 16 MSYS2 source packages they are
built from. Nothing here is modified by this project: the files are as downloaded from https://repo.msys2.org/mingw/sources/
and checked against their signatures (SIGNATURES.txt, made with MSYS2's own keyring). SHA256SUMS.txt lists the SHA-256 of
every file. Each .src.tar.zst is a zstd-compressed tar archive (7-Zip 23+, `tar --zstd -xf`, bsdtar of Windows 10/11)
whose folder holds: PKGBUILD (the build recipe), .SRCINFO, every patch the recipe applies, and the upstream source
(a tarball with its .sig/.asc, or, for MinGW-w64, a full bare git repository whose commit is named in the PKGBUILD).
The PKGBUILD URLs are the places each upstream file came from; they are not needed to rebuild, because every file the
recipe lists is inside the package (checked 4 Dec 2026: all 75 listed files present, none missing).

Binary package (mingw-w64-x86_64-)  version                      built from source package
----------------------------------  ---------------------------  -------------------------------------------------
SDL2                                2.32.10-1                    mingw-w64-SDL2-2.32.10-1
binutils                            2.47-3                       mingw-w64-binutils-2.47-3
crt                                 14.0.0.r426.g4564ee4b5-1     mingw-w64-crt-14.0.0.r426.g4564ee4b5-1
headers                             14.0.0.r426.g4564ee4b5-1     mingw-w64-headers-14.0.0.r426.g4564ee4b5-1
winpthreads, libwinpthread          14.0.0.r426.g4564ee4b5-1     mingw-w64-winpthreads-14.0.0.r426.g4564ee4b5-1
gcc, libgcc, libstdc++              16.2.0-4                     mingw-w64-gcc-16.2.0-4
gettext-runtime                     1.0-1                        mingw-w64-gettext-1.0-1
gmp                                 6.3.0-2                      mingw-w64-gmp-6.3.0-2
isl                                 0.28-1                       mingw-w64-isl-0.28-1
libiconv                            1.19-1                       mingw-w64-libiconv-1.19-1
mpc                                 1.4.1-1                      mingw-w64-mpc-1.4.1-1
mpfr                                4.2.2-3                      mingw-w64-mpfr-4.2.2-3
ninja                               1.13.2-1                     mingw-w64-ninja-1.13.2-1
windows-default-manifest            20260815-1                   mingw-w64-windows-default-manifest-20260815-1
zlib                                1.3.2-2                      mingw-w64-zlib-1.3.2-2
zstd                                1.5.7-2                      mingw-w64-zstd-1.5.7-2

(Each name above is followed by ".src.tar.zst" and ".src.tar.zst.sig" in this archive.) Note that mingw-w64-crt-...,
-headers-... and -winpthreads-... each carry the whole MinGW-w64 repository, hence their size.

The project's own source (Pedestal.exe, FourSwordsRecomp, gba_recompile): https://github.com/Jyhsus/FourSwordsRecomp

ESPANOL. Este archivo contiene, para los 19 paquetes binarios de MSYS2 cuyos archivos van en Pedestal-win64.zip (con sus
versiones, licencias y comprobaciones de integridad en licenses\TOOLS-PACKAGES.txt del ZIP), los 16 paquetes fuente de
MSYS2 con que se construyen. Este proyecto no modifica nada: los archivos son los descargados de
https://repo.msys2.org/mingw/sources/ y comprobados contra sus firmas (SIGNATURES.txt, con el llavero de MSYS2).
SHA256SUMS.txt da el SHA-256 de cada archivo. Cada .src.tar.zst es un tar comprimido con zstd (7-Zip 23+,
`tar --zstd -xf`, bsdtar de Windows 10/11) cuya carpeta contiene: PKGBUILD (la receta de compilacion), .SRCINFO, cada parche
que aplica la receta y el codigo original (un tarball con su .sig/.asc o, para MinGW-w64, un repositorio git completo cuyo
commit nombra el PKGBUILD). Las URL del PKGBUILD son de donde salio cada archivo original; no hacen falta para recompilar,
porque todo archivo que la receta lista esta dentro del paquete (comprobado el 4 dic 2026: los 75 archivos listados estan, no falta ninguno).
La tabla de arriba dice que paquete fuente construye cada paquete binario. mingw-w64-crt, -headers y -winpthreads llevan cada
uno todo el repositorio de MinGW-w64, de ahi su tamano. Codigo propio del proyecto: https://github.com/Jyhsus/FourSwordsRecomp
