# OpenSSL 3's libcrypto, which libssl needs.
LIB=crypto
# Windows serves stdio only for now: no TLS listener, no OpenSSL.
PLATFORMS=-win
IMPORT=pkg:openssl
IMPORT_HEADERS=openssl/crypto.h
.include "mk.lib.mk"
