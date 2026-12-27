/// @file TestInput.h
/// The mouse and the keys, as a user has them, for the self test and the
/// screenshots.
#pragma once

#include <QEvent>
#include <QPointF>

class QWidget;

namespace testinput {

void mouse(QWidget *w, QEvent::Type type, QPointF at, Qt::MouseButton b,
           Qt::MouseButtons held, Qt::KeyboardModifiers mods = {});

/// A click of the left button.
void click(QWidget *w, QPointF at, Qt::KeyboardModifiers mods = {});

/// A key pressed and released.
void key(QWidget *w, int key);

} // namespace testinput
