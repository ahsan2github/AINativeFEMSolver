#pragma once
// Log files for finding problems. Without an object of this class nothing is logged.
#include <QFile>
#include <QLoggingCategory>
#include <QString>

Q_DECLARE_LOGGING_CATEGORY(processLog)      // starts, ends and error output of the child processes

// While it exists: writes the messages of Qt, QML and processLog to workbench.log in 'folder', and tells solver processes
// that start meanwhile to write their own log there (ThermalSolver/python/debug_log.py).
class DebugLog
{
public:
    explicit DebugLog(const QString &folder);
    ~DebugLog();
    DebugLog(const DebugLog &) = delete;
    DebugLog &operator=(const DebugLog &) = delete;

private:
    static void write(QtMsgType type, const QMessageLogContext &context, const QString &message);
    QtMessageHandler m_previous = nullptr;
};
