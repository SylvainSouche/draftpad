# Qt's OpenGL headers include GL/gl.h, which the ports put under
# /usr/local/include; Qt's .pc files do not name that folder.
CXXFLAGS+=-isystem /usr/local/include
