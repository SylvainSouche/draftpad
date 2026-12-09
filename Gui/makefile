# Gui framework: the Qt 6 GUI, one client of the core, linked in-process.
# Model comes last: bmake-it gives the linker the library folder of the
# last framework of PREREQS only (each -L expands _pb late), and the GUI
# links libdpmodel; Plugins is here for the build order.
PREREQS=External Plugins Model
.include "mk.framework.mk"
