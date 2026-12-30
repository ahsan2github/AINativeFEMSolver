#pragma once
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "workbench/solver_client.h"

// The shape, optional mesh overlay, and visually picked CAD faces of the current model, for the 3D view.
class GeometryViewModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in C++")
    Q_PROPERTY(QString file READ file NOTIFY changed)               // empty: nothing to show
    Q_PROPERTY(QString meshFile READ meshFile NOTIFY changed)       // empty: no mesh overlay
    Q_PROPERTY(bool hasCadFaces READ hasCadFaces NOTIFY changed)    // true when a CAD .brep is shown
    Q_PROPERTY(QString message READ message NOTIFY changed)         // why the shape cannot be shown
    Q_PROPERTY(QVariantList selectedFaces READ selectedFaces NOTIFY selectedFacesChanged)

public:
    explicit GeometryViewModel(workbench::SolverClient &solver, QObject *parent = nullptr) : QObject(parent), m_solver(solver)
    {
        m_solver.m_callbacks.m_onGeometryChanged = [this] {
            const QString nextFile = file();
            if (nextFile != m_lastFile) {
                m_lastFile = nextFile;
                if (!m_selectedFaces.isEmpty()) {
                    m_selectedFaces.clear();
                    emit selectedFacesChanged();
                }
            }
            emit changed();
        };
    }
    QString file() const { return QString::fromStdString(m_solver.geometryFile()); }
    QString meshFile() const { return QString::fromStdString(m_solver.meshFile()); }
    bool hasCadFaces() const { return file().endsWith(QStringLiteral(".brep"), Qt::CaseInsensitive); }
    QString message() const { return QString::fromStdString(m_solver.geometryMessage()); }
    QVariantList selectedFaces() const { return m_selectedFaces; }

    Q_INVOKABLE void setSelectedFaces(const QVariantList &faces)
    {
        if (faces == m_selectedFaces)
            return;
        m_selectedFaces = faces;
        emit selectedFacesChanged();
    }

    Q_INVOKABLE void clearSelection()
    {
        if (!m_selectedFaces.isEmpty()) {
            m_selectedFaces.clear();
            emit selectedFacesChanged();
        }
        emit clearSelectionRequested();
    }

signals:
    void changed();
    void selectedFacesChanged();
    void clearSelectionRequested();

private:
    workbench::SolverClient &m_solver;
    QString m_lastFile;
    QVariantList m_selectedFaces;
};
