#!/bin/sh
# Builds Lua 5.4 as C++ into a prefix, for systems whose packages have it
# only as C: its errors are then exceptions, and destructors run.
#
#     sh scripts/build_lua.sh PREFIX [lua-5.4.8.tar.gz]
#
# Then PKG_CONFIG_PATH=PREFIX/lib/pkgconfig for bmake. Without the sources
# given, they are fetched from lua.org; they are checked either way.
set -eu
version=5.4.8
sum=4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae

prefix=${1:?usage: build_lua.sh PREFIX [SOURCES]}
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
if [ $# -gt 1 ]; then
    cp "$2" "$work/lua.tar.gz"
elif command -v curl > /dev/null; then
    curl -fsSL --retry 3 -o "$work/lua.tar.gz" \
        "https://www.lua.org/ftp/lua-$version.tar.gz"
else
    fetch -q -o "$work/lua.tar.gz" \
        "https://www.lua.org/ftp/lua-$version.tar.gz"
fi
found=$(openssl dgst -sha256 "$work/lua.tar.gz" | sed 's/.*= *//')
if [ "$found" != "$sum" ]; then
    echo "build_lua.sh: these are not the sources of Lua $version" >&2
    exit 1
fi
tar -xzf "$work/lua.tar.gz" -C "$work"
cd "$work/lua-$version/src"
for file in l*.c; do
    case $file in
    lua.c | luac.c) ;; # the programs
    *) ${CXX:-c++} -x c++ -O2 -fPIC -DLUA_USE_POSIX -c "$file" ;;
    esac
done
include=$prefix/include/lua5.4
mkdir -p "$include" "$prefix/lib/pkgconfig"
cp lua.h luaconf.h lualib.h lauxlib.h "$include"
rm -f "$prefix/lib/liblua5.4-c++.a"
ar rcs "$prefix/lib/liblua5.4-c++.a" ./*.o
cat > "$prefix/lib/pkgconfig/lua5.4-c++.pc" << END
prefix=$prefix
libdir=$prefix/lib
includedir=$include
Name: Lua
Description: Lua $version built as C++
Version: $version
Libs: -L$prefix/lib -llua5.4-c++ -lm
Cflags: -I$include
END
echo "Lua $version, as C++, is in $prefix"
