# On Windows the local socket and the TLS listener are not ported yet
# (LocalServer.cpp serves stdio only there): no OpenSSL to link.
LIBS:=${LIBS:Nssl:Ncrypto}
