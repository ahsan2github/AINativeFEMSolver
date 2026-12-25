#include "partviewitem.h"

#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>

#include <exception>
#include <memory>

#include "partviewer/part_viewer.h"

using partviewer::PartViewer;

// Lives on Qt's render thread, with Qt's OpenGL context current.
class PartViewItem::ViewRenderer : public QQuickFramebufferObject::Renderer
{
public:
    void synchronize(QQuickFramebufferObject *item) override        // the GUI thread waits meanwhile
    {
        auto *view = static_cast<PartViewItem *>(item);
        m_item = view;
        if (view->m_colorsAreNew) {
            const QColor b = view->m_background, e = view->m_edges;
            m_tasks << [b, e](PartViewer &v) {
                v.setColors({b.redF(), b.greenF(), b.blueF()}, {e.redF(), e.greenF(), e.blueF()});
            };
            view->m_colorsAreNew = false;
        }
        if (view->m_fileIsNew) {
            m_tasks << [this, file = view->m_file.toStdString()](PartViewer &v) { report(QString::fromStdString(v.show(file))); };
            view->m_fileIsNew = false;
        }
        m_tasks << std::exchange(view->m_tasks, {});
    }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        return new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil);
    }

    void render() override
    {
        if (m_broken)
            return;
        try {
            if (!m_viewer)
                m_viewer = std::make_unique<PartViewer>();
            for (const Task &task : std::exchange(m_tasks, {}))
                task(*m_viewer);
            framebufferObject()->bind();                            // loading a part may have changed it
            m_viewer->render(framebufferObject()->width(), framebufferObject()->height());
        } catch (const std::exception &e) {
            m_broken = true;
            report(QString::fromUtf8(e.what()));
        }
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    void report(const QString &error)
    {
        QMetaObject::invokeMethod(m_item, "setError", Qt::QueuedConnection, Q_ARG(QString, error));
    }

    PartViewItem *m_item = nullptr;         // outlives the renderer's calls: Qt synchronizes before it deletes
    std::unique_ptr<PartViewer> m_viewer;
    QList<Task> m_tasks;
    bool m_broken = false;
};

PartViewItem::PartViewItem(QQuickItem *parent) : QQuickFramebufferObject(parent)
{
    setMirrorVertically(true);              // OpenGL counts rows from the bottom
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
}

QQuickFramebufferObject::Renderer *PartViewItem::createRenderer() const { return new ViewRenderer; }

void PartViewItem::later(Task task)
{
    m_tasks << std::move(task);
    update();
}

void PartViewItem::setFile(const QString &file)
{
    if (file == m_file)
        return;
    m_file = file;
    m_fileIsNew = true;
    emit fileChanged();
    update();
}

void PartViewItem::setBackground(const QColor &color)
{
    if (color == m_background)
        return;
    m_background = color;
    m_colorsAreNew = true;
    emit colorsChanged();
    update();
}

void PartViewItem::setEdges(const QColor &color)
{
    if (color == m_edges)
        return;
    m_edges = color;
    m_colorsAreNew = true;
    emit colorsChanged();
    update();
}

void PartViewItem::setError(const QString &error)
{
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}

void PartViewItem::fit() { later([](PartViewer &v) { v.fit(); }); }
void PartViewItem::lookFromCorner() { later([](PartViewer &v) { v.lookFromCorner(); }); }

QPoint PartViewItem::pixels(const QPointF &position) const
{
    return (position * (window() ? window()->effectiveDevicePixelRatio() : 1.0)).toPoint();
}

void PartViewItem::mousePressEvent(QMouseEvent *event)
{
    m_last = pixels(event->position());
    if (event->button() == Qt::LeftButton)
        later([p = m_last](PartViewer &v) { v.startRotation(p.x(), p.y()); });
    event->accept();
}

void PartViewItem::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint p = pixels(event->position()), d = p - m_last;
    m_last = p;
    if (event->buttons() & Qt::LeftButton)
        later([p](PartViewer &v) { v.rotate(p.x(), p.y()); });
    else
        later([d](PartViewer &v) { v.pan(d.x(), d.y()); });
    event->accept();
}

void PartViewItem::mouseDoubleClickEvent(QMouseEvent *event)
{
    fit();
    event->accept();
}

void PartViewItem::wheelEvent(QWheelEvent *event)
{
    const QPoint p = pixels(event->position());
    later([p, steps = event->angleDelta().y() / 120.0](PartViewer &v) { v.zoom(p.x(), p.y(), steps); });
    event->accept();
}
