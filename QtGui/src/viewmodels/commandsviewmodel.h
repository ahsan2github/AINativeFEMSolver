#pragma once
#include <QHash>
#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "workbench/commands.h"
#include "workbench/form.h"
#include "workbench/solver_client.h"

// Menus, tabs, the form of the selected command, and the results of everything that was run.
class CommandsViewModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in C++")
    Q_PROPERTY(QVariantList menus READ menus CONSTANT)
    Q_PROPERTY(int currentMenu READ currentMenu NOTIFY tabsChanged)
    Q_PROPERTY(bool menuOpen READ menuOpen NOTIFY tabsChanged)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY tabsChanged)
    Q_PROPERTY(QString note READ note NOTIFY tabsChanged)
    Q_PROPERTY(QString currentCommand READ currentCommand NOTIFY commandChanged)
    Q_PROPERTY(QString page READ page NOTIFY commandChanged)
    Q_PROPERTY(QString description READ description NOTIFY commandChanged)
    Q_PROPERTY(QVariantList fields READ fields NOTIFY fieldsChanged)
    Q_PROPERTY(QVariantMap errors READ errors NOTIFY errorsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool cancellable READ cancellable NOTIFY busyChanged)        // a run from a form; the chat has its own stop
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)        // 0 to 1; negative: unknown
    Q_PROPERTY(QVariantList activities READ activities NOTIFY activitiesChanged)
    Q_PROPERTY(int shownActivity READ shownActivity WRITE setShownActivity NOTIFY shownActivityChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY shownActivityChanged)
    Q_PROPERTY(QString modelSummary READ modelSummary NOTIFY modelChanged)
    Q_PROPERTY(QVariantList definedSurfaces READ definedSurfaces NOTIFY modelChanged)
    Q_PROPERTY(QString resultsFolder READ resultsFolder NOTIFY modelChanged)

public:
    explicit CommandsViewModel(workbench::SolverClient &solver, QObject *parent = nullptr);

    QVariantList menus() const;
    int currentMenu() const { return m_menu; }
    bool menuOpen() const { return m_menuOpen; }
    QVariantList groups() const;
    QString note() const;
    QString currentCommand() const { return QString::fromStdString(m_command.m_label); }
    QString page() const;                   // "", "form", or the name of a settings page
    QString description() const;
    QVariantList fields() const { return m_fieldList; }
    QVariantMap errors() const { return m_errors; }
    bool busy() const { return m_solver.busy(); }
    bool cancellable() const { return m_solver.cancellable(); }
    QString progressText() const { return QString::fromStdString(m_solver.progressText()); }
    double progress() const { return m_solver.progress(); }
    QVariantList activities() const { return m_activities; }          // newest first
    int shownActivity() const { return m_shown; }
    void setShownActivity(int row);
    QVariantList results() const;
    QString modelSummary() const;
    QVariantList definedSurfaces() const;
    QString resultsFolder() const;

    Q_INVOKABLE void selectMenu(int index);
    Q_INVOKABLE void toggleMenu(int index);
    Q_INVOKABLE void selectCommand(int group, int command);
    Q_INVOKABLE QString value(const QString &field) const;
    Q_INVOKABLE void setValue(const QString &field, const QString &text);
    Q_INVOKABLE void run();
    Q_INVOKABLE void defineCadSurface(const QString &name, const QVariantList &faces);
    Q_INVOKABLE void openResultsFolder() const;
    Q_INVOKABLE void cancel() { m_solver.cancel(); }

public slots:
    void solverChanged();                   // the solver connected, or stopped

signals:
    void tabsChanged();
    void commandChanged();
    void fieldsChanged();
    void errorsChanged();
    void busyChanged();
    void progressChanged();
    void activitiesChanged();
    void shownActivityChanged();
    void modelChanged();
    void cadSurfaceDefined();

private:
    void updateFields();
    void addActivity(const workbench::Activity &activity);

    workbench::SolverClient &m_solver;
    int m_menu = 2;                         // Geometry
    bool m_menuOpen = false;
    workbench::Command m_command;
    std::vector<workbench::FormField> m_fields;
    QVariantList m_fieldList;
    QVariantMap m_errors;
    QHash<QString, QVariantMap> m_values;   // typed text by tool, kept while the user looks at other tabs
    QVariantList m_activities;
    int m_shown = 0;
};
