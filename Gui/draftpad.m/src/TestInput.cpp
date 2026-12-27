// Mouse and key events sent to a widget.
#include "TestInput.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWidget>

void testinput::mouse(QWidget *w, QEvent::Type type, QPointF at,
                      Qt::MouseButton b, Qt::MouseButtons held,
                      Qt::KeyboardModifiers mods)
{
    QMouseEvent e(type, at, w->mapToGlobal(at), b, held, mods);
    QApplication::sendEvent(w, &e);
}

void testinput::click(QWidget *w, QPointF at, Qt::KeyboardModifiers mods)
{
    mouse(w, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, mods);
    mouse(w, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton,
          mods);
    mouse(w, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton,
          mods);
}

void testinput::key(QWidget *w, int k)
{
    QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier);
    QApplication::sendEvent(w, &press);
    QKeyEvent release(QEvent::KeyRelease, k, Qt::NoModifier);
    QApplication::sendEvent(w, &release);
}
