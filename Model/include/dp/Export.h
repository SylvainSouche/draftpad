/// @file Export.h
/// Export macro of the draftpad core library (libdpmodel).
#pragma once

#include <bmk_export.h>

#if defined(DPMODEL_BUILDING)
/// Marks a class or function as part of libdpmodel's public interface.
#  define DP_API BMK_DLLEXPORT
#else
/// Marks a class or function as part of libdpmodel's public interface.
#  define DP_API BMK_DLLIMPORT
#endif
