# The basic plugin: points, lines, circles, arcs, guides, texts, and the
# standard constraints and dimensions.
LIB=dpp_basic
SHLIB_MAJOR=1
CXXSTD=c++20
LIBS=dpmodel
TESTS_CXX=basic_test api_test keep_test damage_test samples \
	solver_scale solver_compare
# Where the test of the sample drawings finds them. A Windows program does
# not know Cygwin's paths.
SAMPLES_DIR!=cygpath -m ${.CURDIR:H:H:Q}/test/samples 2>/dev/null || \
	echo ${.CURDIR:H:H:Q}/test/samples
CXXFLAGS+=-DSAMPLES_DIR='"${SAMPLES_DIR}"'
.include "mk.lib.mk"

# How the solver scales: `bmake scale`, or some sizes only, or other limits
# `bmake scale SCALE_ARGS="--sizes 10 100 1000"`.
SCALE_ARGS?=
.include "${.CURDIR}/../../scripts/python.mk"
scale: all _build_tests
	@${PYTHON} ${.CURDIR}/../../scripts/solver_scale.py \
		${.CURDIR}/${BUILD_ROOT}/tests/solver_scale ${SCALE_ARGS}
.PHONY: scale
