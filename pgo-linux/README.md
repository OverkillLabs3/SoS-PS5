# Profile of the graphics engine, Linux

Recorded with GCC 15.3 on Linux (AMD BC-250, RADV) in the menus, the opening, the first boss fight and the first
areas, starting with an empty shader cache. Used by default for Linux builds with GCC 15. GCC itself takes a profile
of exactly its own version only, so `FitProfile.py` makes a copy for any other 15.x when CMake runs. Other major
versions of GCC cannot read it and build without it. Functions changed since then are simply optimized without it. To
record it again: build with `-DANYPS5_PGO=generate -DANYPS5_PGO_DIR=<folder>`, play for a few minutes, copy the
`.gcda` files here.
