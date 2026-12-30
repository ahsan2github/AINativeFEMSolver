#pragma once
#include <QColor>
#include <QQuickFramebufferObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <optional>

namespace partviewer { class PartViewer; }

// The 3D view of a part as a Qt Quick item: other items can lie on top of it. The drawing itself is in PartViewer/.
// Left click: pick CAD face. Left drag: rotate. Right or middle button: move. Wheel: zoom. Double click: show the whole part.
// Needs a window that Qt draws with OpenGL.
class PartViewItem : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)                 // .brep or .obj, in mm
    Q_PROPERTY(QString meshFile READ meshFile WRITE setMeshFile NOTIFY meshFileChanged) // optional .obj wireframe overlay, in mm
    Q_PROPERTY(bool meshVisible READ meshVisible WRITE setMeshVisible NOTIFY meshVisibleChanged)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY colorsChanged)
    Q_PROPERTY(QColor edges READ edges WRITE setEdges NOTIFY colorsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList selectedFaces READ selectedFaces NOTIFY selectedFacesChanged)

public:
    explicit PartViewItem(QQuickItem *parent = nullptr);

    Renderer *createRenderer() const override;

    QString file() const { return m_file; }
    void setFile(const QString &file);
    QString meshFile() const { return m_meshFile; }
    void setMeshFile(const QString &file);
    bool meshVisible() const { return m_meshVisible; }
    void setMeshVisible(bool visible);
    QColor background() const { return m_background; }
    void setBackground(const QColor &color);
    QColor edges() const { return m_edges; }
    void setEdges(const QColor &color);
    QString error() const { return m_error; }
    QVariantList selectedFaces() const { return m_selectedFaces; }

    Q_INVOKABLE void fit();
    Q_INVOKABLE void lookFromCorner();
    Q_INVOKABLE void clearSelection();

signals:
    void fileChanged();
    void meshFileChanged();
    void meshVisibleChanged();
    void colorsChanged();
    void errorChanged();
    void selectedFacesChanged();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    class ViewRenderer;
    using Task = std::function<void(partviewer::PartViewer &)>;

    void later(Task task);                  // runs on the render thread, before the next picture
    QPoint pixels(const QPointF &position) const;
    Q_INVOKABLE void setError(const QString &error);
    Q_INVOKABLE void setSelectedFaces(const QVariantList &faces);

    QString m_file;
    QString m_meshFile;
    bool m_meshVisible = true;
    QColor m_background = Qt::white;
    QColor m_edges = Qt::black;
    QString m_error;
    QVariantList m_selectedFaces;
    QPoint m_last;
    QPoint m_pressPos;
    QPoint m_lastHover;
    bool m_leftPressed = false;
    bool m_dragging = false;
    std::optional<QPoint> m_pendingHover;
    bool m_clearHoverPending = false;
    QList<Task> m_tasks;
    bool m_fileIsNew = true;
    bool m_meshFileIsNew = false;
    bool m_meshVisibleIsNew = true;
    bool m_colorsAreNew = true;
};
