#pragma once
#include <QColor>
#include <QQuickFramebufferObject>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace partviewer { class PartViewer; }

// The 3D view of a part as a Qt Quick item: other items can lie on top of it. The drawing itself is in PartViewer/.
// Left button: rotate. Right or middle button: move. Wheel: zoom. Double click: show the whole part.
// Needs a window that Qt draws with OpenGL.
class PartViewItem : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)         // .brep or .obj, in mm
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY colorsChanged)
    Q_PROPERTY(QColor edges READ edges WRITE setEdges NOTIFY colorsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit PartViewItem(QQuickItem *parent = nullptr);

    Renderer *createRenderer() const override;

    QString file() const { return m_file; }
    void setFile(const QString &file);
    QColor background() const { return m_background; }
    void setBackground(const QColor &color);
    QColor edges() const { return m_edges; }
    void setEdges(const QColor &color);
    QString error() const { return m_error; }

    Q_INVOKABLE void fit();
    Q_INVOKABLE void lookFromCorner();

signals:
    void fileChanged();
    void colorsChanged();
    void errorChanged();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    class ViewRenderer;
    using Task = std::function<void(partviewer::PartViewer &)>;

    void later(Task task);                  // runs on the render thread, before the next picture
    QPoint pixels(const QPointF &position) const;
    Q_INVOKABLE void setError(const QString &error);

    QString m_file;
    QColor m_background = Qt::white;
    QColor m_edges = Qt::black;
    QString m_error;
    QPoint m_last;
    QList<Task> m_tasks;
    bool m_fileIsNew = true;
    bool m_colorsAreNew = true;
};
