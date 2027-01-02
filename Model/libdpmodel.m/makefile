# The draftpad core model library.
# @impl 0f87-6b19-659b-6168
LIB=dpmodel
LIBS=lua5.4-c++ ssl crypto
SHLIB_MAJOR=1
CXXSTD=c++20
TESTS_CXX=model_test limits_test
# The servers run threads: FreeBSD links libthr only when asked.
LDFLAGS+=-pthread
.include "mk.lib.mk"
