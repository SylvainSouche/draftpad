/// @file Palette.h
/// The GUI's colors, in one place, so that the view, the tree's icons
/// and the toolbars say the same thing with the same color.
#pragma once

#include <QColor>

namespace palette {

inline const QColor background(0xfb, 0xfb, 0xfc);
inline const QColor geometry(0x20, 0x20, 0x20);
inline const QColor construction(0x80, 0x80, 0x80);
inline const QColor guide(0x7a, 0x9c, 0xc0);
/// Other tabs' geometry: faint construction lines, to snap to.
inline const QColor otherTab(0xb8, 0xb8, 0xc4);
/// The hidden world's tint, over the background.
inline const QColor hiddenWorld(0x3c, 0xa0, 0x5a, 0x28);
/// What cannot be used now: icons of disabled commands.
inline const QColor disabled(0xa8, 0xac, 0xb2);
/// The frame: Origin and the axes.
inline const QColor frame(0xd0, 0x20, 0x20);
/// The interface's accent: what is current, checked or focused.
inline const QColor accent(0x1e, 0x6f, 0xd9);
/// What a click would take, snaps and previews.
inline const QColor hover(0x1e, 0x6f, 0xd9);
inline const QColor selected(0x8e, 0x44, 0xad);
/// The current layer's folder, in the tree.
inline const QColor currentLayer(0xdc, 0xe9, 0xfa);
/// Constraints: green, orange once their group has no degree of
/// freedom left, deep red when the solve cannot satisfy them.
inline const QColor constraint(0x1e, 0x9e, 0x48);
inline const QColor full(0xe0, 0x8a, 0x00);
inline const QColor over(0xa0, 0x00, 0x1a);
inline const QColor annotation(0x40, 0x50, 0x60);
inline const QColor rulerBack(0xe8, 0xe8, 0xe8);
inline const QColor rulerInk(0x50, 0x50, 0x50);

} // namespace palette
