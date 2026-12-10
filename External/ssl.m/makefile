# OpenSSL 3, for the TLS of network access (libssl, with libcrypto as
# its own dependency).
LIB=ssl
# Windows serves stdio only for now: no TLS listener, no OpenSSL.
PLATFORMS=-win
IMPORT=pkg:openssl
IMPORT_HEADERS=openssl
.include "mk.lib.mk"
