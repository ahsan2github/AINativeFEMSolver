#include "partviewitem.h"

#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>

#include <exception>
#include <memory>

#include "partviewer/part_viewer.h"

using partviewer::PartViewer;

namespace {
constexpr int kDragThresholdPixels = 6;
constexpr int kHoverStepPixels = 2;
} // namespace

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
            m_tasks << [this, file = view->m_file.toStdString()](PartViewer &viewer) {
                reportError(QString::fromStdString(viewer.show(file)));
                reportSelectedFaces({});
            };
            view->m_fileIsNew = false;
        }
        if (view->m_meshFileIsNew) {
            m_tasks << [this, meshFile = view->m_meshFile.toStdString()](PartViewer &viewer) {
                const std::string err = viewer.showMesh(meshFile);
                if (!err.empty())
                    reportError(QString::fromStdString(err));
            };
            view->m_meshFileIsNew = false;
        }
        if (view->m_meshVisibleIsNew) {
            const bool visible = view->m_meshVisible;
            m_tasks << [visible](PartViewer &viewer) { viewer.setMeshVisible(visible); };
            view->m_meshVisibleIsNew = false;
        }
        m_tasks << std::exchange(view->m_tasks, {});
        if (view->m_clearHoverPending) {
            m_tasks << [](PartViewer &viewer) { viewer.clearHover(); };
            view->m_clearHoverPending = false;
            view->m_pendingHover.reset();
        } else if (view->m_pendingHover.has_value()) {
            const QPoint hoverPos = *view->m_pendingHover;
            m_tasks << [hoverPos](PartViewer &viewer) { viewer.hover(hoverPos.x(), hoverPos.y()); };
            view->m_pendingHover.reset();
        }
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
            reportError(QString::fromUtf8(error.what()));
        }
        QQuickOpenGLUtils::resetOpenGLState();
    }

    void reportSelectedFaces(const std::vector<int> &faces)
    {
        QVariantList list;
        list.reserve(qsizetype(faces.size()));
        for (int face : faces)
            list << face;
        QMetaObject::invokeMethod(m_item, "setSelectedFaces", Qt::QueuedConnection, Q_ARG(QVariantList, list));
    }

private:
    void reportError(const QString &error)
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
    setAcceptHoverEvents(true);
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

void PartViewItem::setMeshFile(const QString &file)
{
    if (file == m_meshFile)
        return;
    m_meshFile = file;
    m_meshFileIsNew = true;
    emit meshFileChanged();
    update();
}

void PartViewItem::setMeshVisible(bool visible)
{
    if (visible == m_meshVisible)
        return;
    m_meshVisible = visible;
    m_meshVisibleIsNew = true;
    emit meshVisibleChanged();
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

void PartViewItem::setSelectedFaces(const QVariantList &faces)
{
    if (faces == m_selectedFaces)
        return;
    m_selectedFaces = faces;
    emit selectedFacesChanged();
}

void PartViewItem::fit() { later([](PartViewer &viewer) { viewer.fit(); }); }
void PartViewItem::lookFromCorner() { later([](PartViewer &viewer) { viewer.lookFromCorner(); }); }

void PartViewItem::clearSelection()
{
    setSelectedFaces({});
    later([](PartViewer &viewer) { viewer.clearSelection(); });
}

QPoint PartViewItem::pixels(const QPointF &position) const
{
    return (position * (window() ? window()->effectiveDevicePixelRatio() : 1.0)).toPoint();
}

void PartViewItem::mousePressEvent(QMouseEvent *event)
{
    m_last = pixels(event->position());
    m_pressPos = m_last;
    m_dragging = false;
    m_leftPressed = event->button() == Qt::LeftButton;
    if (m_leftPressed)
        later([start = m_last](PartViewer &viewer) { viewer.startRotation(start.x(), start.y()); });
    event->accept();
}

void PartViewItem::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint position = pixels(event->position()), moved = position - m_last;
    m_last = position;
    if (event->buttons() & Qt::LeftButton) {
        if (!m_dragging && (position - m_pressPos).manhattanLength() >= kDragThresholdPixels)
            m_dragging = true;
        if (m_dragging)
            later([position](PartViewer &viewer) { viewer.rotate(position.x(), position.y()); });
    } else {
        m_dragging = true;
        later([moved](PartViewer &viewer) { viewer.pan(moved.x(), moved.y()); });
    }
    event->accept();
}

void PartViewItem::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_leftPressed && !m_dragging
        && m_file.endsWith(QStringLiteral(".brep"), Qt::CaseInsensitive)) {
        const QPoint clickPos = pixels(event->position());
        later([this, clickPos](PartViewer &viewer) {
            const std::vector<int> faces = viewer.pickFace(clickPos.x(), clickPos.y());
            QVariantList list;
            list.reserve(qsizetype(faces.size()));
            for (int face : faces)
                list << face;
            QMetaObject::invokeMethod(this, "setSelectedFaces", Qt::QueuedConnection, Q_ARG(QVariantList, list));
        });
    }
    m_leftPressed = false;
    m_dragging = false;
    event->accept();
}

void PartViewItem::mouseDoubleClickEvent(QMouseEvent *event)
{
    m_dragging = true;
    fit();
    event->accept();
}

void PartViewItem::hoverMoveEvent(QHoverEvent *event)
{
    if (m_leftPressed || !m_file.endsWith(QStringLiteral(".brep"), Qt::CaseInsensitive))
        return;
    const QPoint position = pixels(event->position());
    if ((position - m_lastHover).manhattanLength() < kHoverStepPixels)
        return;
    m_lastHover = position;
    m_pendingHover = position;
    m_clearHoverPending = false;
    update();
}

void PartViewItem::hoverLeaveEvent(QHoverEvent *)
{
    if (!m_file.endsWith(QStringLiteral(".brep"), Qt::CaseInsensitive))
        return;
    m_pendingHover.reset();
    m_clearHoverPending = true;
    update();
}

void PartViewItem::wheelEvent(QWheelEvent *event)
{
    const QPoint position = pixels(event->position());
    later([position, steps = event->angleDelta().y() / 120.0](PartViewer &viewer) { viewer.zoom(position.x(), position.y(), steps); });
    event->accept();
}
