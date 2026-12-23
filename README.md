# Lutra3D

## Purpose
Lutra3D is a 3D renderer built on [LutraGFX](https://github.com/EilifTS/lutra-gfx).

## CMake support
Lutra3D can be integrated as a static library using cmake. It brings LutraGFX along.

```cmake

include(FetchContent)
FetchContent_Declare(lutra-3d
    GIT_REPOSITORY https://github.com/EilifTS/lutra-3d.git
    GIT_TAG <Some tag>
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL
    SYSTEM)
FetchContent_MakeAvailable(lutra-3d)
target_link_libraries(<Your target> lutra-3d)

```

The tests and samples are only built by default when Lutra3D is the main project.

If your project also uses LutraGFX directly, declare it with `FetchContent_Declare(lutra-gfx ...)` before Lutra3D is made
available. There is then only one LutraGFX, in the version that you chose.

## Building
```
cmake -B build
cmake --build build
ctest --test-dir build
```

To work on LutraGFX at the same time, configure with `-DFETCHCONTENT_SOURCE_DIR_LUTRA-GFX=<path to lutra-gfx>`, which
uses your local copy instead of downloading it.
