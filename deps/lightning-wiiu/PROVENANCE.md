# GNU lightning for Wii U

`src/` holds the files of GNU lightning
`7bbae46fd6008759f63d87f98bf6d4297dc2177d`
(https://git.savannah.gnu.org/git/lightning.git) that the library needs,
plus `src/config.h` from

    ./configure --host=powerpc-eabi --disable-shared --enable-static \
      CC=powerpc-eabi-gcc 'CFLAGS=-g -O2 -D__powerpc__ -D__ppc__'

One Wii U change, `src/wiiu-jit_flush.patch` (already applied in
`src/lib/jit_ppc.c`): wut has no `sysconf`/`__clear_cache`, so `jit_flush`
writes back and invalidates the cache lines itself.

Licence: LGPL-3.0-or-later (`src/COPYING.LESSER`).
