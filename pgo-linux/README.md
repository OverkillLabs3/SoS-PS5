# Profile of the graphics engine, Linux

Recorded with GCC 15.3 on Linux (AMD BC-250, RADV) in the menus, the opening, the first boss fight and the first
areas, starting with an empty shader cache. Used by default for Linux builds with GCC 15. GCC itself takes a profile
of exactly its own version only, so `FitProfile.py` makes a copy for any other 15.x when CMake runs. Other major
versions of GCC cannot read it and build without it. Functions changed since then are simply optimized without it.

GCC finds functions that are local to a file by the full path of the source. The whole profile is therefore only used
when the source is in `/home/bc250/ports/SoS-PS5`, where it was recorded; the workflow on GitHub builds there. In any
other folder those functions are optimized without it.

To record it again: build with `-DANYPS5_PGO=generate -DANYPS5_PGO_DIR=<folder>`, play for a few minutes, copy the
`.gcda` files here, and change the folder in the workflow to the one you built in.
