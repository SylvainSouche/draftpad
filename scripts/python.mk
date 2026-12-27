# PYTHON: the Python 3 that runs the scripts. FreeBSD may have it only under
# the name of its version.
.if !defined(PYTHON)
PYTHON!=for p in python3 python3.14 python3.13 python3.12 python3.11; do \
		command -v $$p && exit; done; echo python3
.endif
