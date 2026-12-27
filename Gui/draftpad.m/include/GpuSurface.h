/// @file GpuSurface.h
/// The GPU renderer of the view: an OpenGL surface over the viewer
/// that draws what the viewer draws, through QPainter's OpenGL engine.
#pragma once

#include <QOpenGLWidget>

class Viewer;

/// A surface over the view that OpenGL draws it on.
class GpuSurface : public QOpenGLWidget {
public:
    explicit GpuSurface(Viewer &viewer);

    /// Whether this machine gives an OpenGL context to draw with; when
    /// it does not, the viewer keeps its CPU renderer.
    static bool available();

protected:
    void paintGL() override;

private:
    Viewer &viewer_;
};
