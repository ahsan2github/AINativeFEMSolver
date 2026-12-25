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
            const QColor background = view->m_background, edges = view->m_edges;
            m_tasks << [background, edges](PartViewer &viewer) {
                viewer.setColors({background.redF(), background.greenF(), background.blueF()}, {edges.redF(), edges.greenF(), edges.blueF()});
            };
            view->m_colorsAreNew = false;
        }
        if (view->m_fileIsNew) {
            m_tasks << [this, file = view->m_file.toStdString()](PartViewer &viewer) { report(QString::fromStdString(viewer.show(file))); };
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
        } catch (const std::exception &error) {
            m_broken = true;
            report(QString::fromUtf8(error.what()));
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

void PartViewItem::fit() { later([](PartViewer &viewer) { viewer.fit(); }); }
void PartViewItem::lookFromCorner() { later([](PartViewer &viewer) { viewer.lookFromCorner(); }); }

QPoint PartViewItem::pixels(const QPointF &position) const
{
    return (position * (window() ? window()->effectiveDevicePixelRatio() : 1.0)).toPoint();
}

void PartViewItem::mousePressEvent(QMouseEvent *event)
{
    m_last = pixels(event->position());
    if (event->button() == Qt::LeftButton)
        later([start = m_last](PartViewer &viewer) { viewer.startRotation(start.x(), start.y()); });
    event->accept();
}

void PartViewItem::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint position = pixels(event->position()), moved = position - m_last;
    m_last = position;
    if (event->buttons() & Qt::LeftButton)
        later([position](PartViewer &viewer) { viewer.rotate(position.x(), position.y()); });
    else
        later([moved](PartViewer &viewer) { viewer.pan(moved.x(), moved.y()); });
    event->accept();
}

void PartViewItem::mouseDoubleClickEvent(QMouseEvent *event)
{
    fit();
    event->accept();
}

void PartViewItem::wheelEvent(QWheelEvent *event)
{
    const QPoint position = pixels(event->position());
    later([position, steps = event->angleDelta().y() / 120.0](PartViewer &viewer) { viewer.zoom(position.x(), position.y(), steps); });
    event->accept();
}
