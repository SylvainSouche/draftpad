# Lua 5.4, the embedded scripting language, built as C++: its errors
# are exceptions, so C++ destructors run when a script fails. Include
# lua.h, lualib.h and lauxlib.h directly (not lua.hpp, which declares
# them extern "C").
LIB=lua5.4-c++
IMPORT=pkg:lua5.4-c++
IMPORT_HEADERS=lua.h luaconf.h lualib.h lauxlib.h
.include "mk.lib.mk"
