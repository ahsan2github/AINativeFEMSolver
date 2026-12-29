#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "workbench/solver_client.h"

// The shape of the current model, for the 3D view.
class GeometryViewModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in C++")
    Q_PROPERTY(QString file READ file NOTIFY changed)               // empty: nothing to show
    Q_PROPERTY(QString message READ message NOTIFY changed)         // why the shape cannot be shown

public:
    explicit GeometryViewModel(workbench::SolverClient &solver, QObject *parent = nullptr) : QObject(parent), m_solver(solver)
    {
        m_solver.m_callbacks.m_onGeometryChanged = [this] { emit changed(); };
    }
    QString file() const { return QString::fromStdString(m_solver.geometryFile()); }
    QString message() const { return QString::fromStdString(m_solver.geometryMessage()); }

signals:
    void changed();

private:
    workbench::SolverClient &m_solver;
};
