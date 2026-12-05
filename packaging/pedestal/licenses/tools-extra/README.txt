Licence texts of the tools that MSYS2 does not put in its own licence folder
=============================================================================
MSYS2's packages for GMP, MPFR, MPC and ISL carry no licence files in /mingw64/share/licenses, so the texts here were
taken from the upstream tarballs that MSYS2 builds those packages from. Those tarballs are in the MSYS2 source packages
published next to this download (see SOURCE-OFFER.txt); each file below is, byte for byte, the file of that name at the
top of the upstream source tree.

Folder    Package (MSYS2)              Upstream tarball                 Licence (as pacman records it)   Files here
--------  ---------------------------  -------------------------------  -------------------------------  ------------------------------------------
gmp       mingw-w64-x86_64-gmp 6.3.0-2 gmp-6.3.0.tar.xz                 "LGPL3 GPL" (GMP is dual: LGPL-3.0-or-later OR GPL-2.0-or-later,
                                                                        stated in its README)            COPYING.LESSERv3 (LGPL-3.0), COPYINGv2
                                                                                                         (GPL-2.0), COPYINGv3 (GPL-3.0)
mpfr      mingw-w64-x86_64-mpfr        mpfr-4.2.2.tar.xz                LGPL-3.0-or-later                COPYING.LESSER (LGPL-3.0), COPYING (GPL-3.0)
          4.2.2-3
mpc       mingw-w64-x86_64-mpc 1.4.1-1 mpc-1.4.1.tar.xz                 LGPL-3.0-or-later                COPYING.LESSER (LGPL-3.0)
isl       mingw-w64-x86_64-isl 0.28-1  isl-0.28.tar.xz                  MIT                              LICENSE (MIT)

windows-default-manifest 20260815-1 (default-manifest.o, linked by the compiler when a program has no manifest of
its own): pacman records "custom:Public Domain". The package has no licence file; its PKGBUILD in the MSYS2 source
package says license=('custom:Public Domain') and builds the object from a short generated manifest.

The LGPL-3.0 and GPL-3.0 texts above are also the licence texts of GMP, MPFR and MPC's own libraries as shipped: the
DLLs libgmp-10.dll, libmpfr-6.dll, libmpc-3.dll and libisl-23.dll in herramientas\mingw64\bin are unmodified builds
of those versions. They are ordinary DLLs that the compiler loads from its own folder, so a rebuilt version can be
put in their place; the corresponding source and the build recipes are in the source packages named in
SOURCE-OFFER.txt. (This note is a description, not legal advice.)
