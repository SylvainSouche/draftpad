# draftpad workspace: Model, Plugins and Gui frameworks.
# @impl 0f87-6b19-659b-6168
PARENT_WS=
.include "mk.workspace.mk"

# The rules of CONTRIBUTING.md that a program can check, before the tests.
.include "${.CURDIR}/scripts/python.mk"
style:
	@${PYTHON} ${.CURDIR}/scripts/check_style.py
test: style

# Every test again in a copy built apart, slower: with the sanitizers, or
# counting the lines they run.
sanitize:
	@${PYTHON} ${.CURDIR}/scripts/sanitize.py
coverage:
	@${PYTHON} ${.CURDIR}/scripts/test_coverage.py
.PHONY: style sanitize coverage
