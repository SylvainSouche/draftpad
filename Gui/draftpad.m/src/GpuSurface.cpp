// The view drawn by OpenGL, where it is there.
#include "GpuSurface.h"

#include "Viewer.h"

#include <QElapsedTimer>
#include <QOffscreenSurface>
#include <QOpenGLFunctions>
#include <QOpenGLContext>
#include <QPainter>
#include <QSurfaceFormat>

#include <cstdio>

// @impl 0f87-6b1a-933d-d70d
namespace {

QSurfaceFormat surfaceFormat()
{
    QSurfaceFormat f = QSurfaceFormat::defaultFormat();
    f.setSamples(4); // antialiasing by multisampling
    return f;
}

} // namespace

GpuSurface::GpuSurface(Viewer &viewer) : QOpenGLWidget(&viewer),
                                         viewer_(viewer)
{
    setFormat(surfaceFormat());
    // The viewer takes the mouse and the keys; this only draws.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
}

bool GpuSurface::available()
{
    static const bool ok = [] {
        QOpenGLContext context;
        context.setFormat(surfaceFormat());
        if (!context.create())
            return false;
        QOffscreenSurface surface;
        surface.setFormat(context.format());
        surface.create();
        return surface.isValid() && context.makeCurrent(&surface);
    }();
    return ok;
}

void GpuSurface::paintGL()
{
    // With DRAFTPAD_PROFILE set, the time the GPU takes too: drawing,
    // then waiting for the GPU to finish.
    static const bool profile = qEnvironmentVariableIsSet("DRAFTPAD_PROFILE");
    QElapsedTimer t;
    if (profile)
        t.start();
    {
        QPainter p(this);
        viewer_.paintView(p);
    }
    if (profile) {
        context()->functions()->glFinish();
        std::fprintf(stderr, "draftpad: gpu finished %.2f ms\n",
                     t.nsecsElapsed() / 1e6);
    }
}
