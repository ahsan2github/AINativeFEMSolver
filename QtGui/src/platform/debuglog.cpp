#include "debuglog.h"

#include <QDateTime>
#include <QDir>
#include <QMutex>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

Q_LOGGING_CATEGORY(processLog, "fem3d.process", QtFatalMsg)     // off, until DebugLog turns it on

namespace {
// For child processes. An empty folder removes the variable.
void setFolderVariable(const QString &folder)
{
#ifdef Q_OS_WIN
    // qputenv() goes through the 8-bit code page and would spoil a user name such as "Jürgen".
    SetEnvironmentVariableW(L"FEM3D_LOG_DIR", folder.isEmpty() ? nullptr : reinterpret_cast<const wchar_t *>(folder.utf16()));
#else
    if (folder.isEmpty())
        qunsetenv("FEM3D_LOG_DIR");
    else
        qputenv("FEM3D_LOG_DIR", folder.toUtf8());
#endif
}
QMutex s_mutex;                         // Qt's render thread writes messages too
QFile s_file;
QtMessageHandler s_next = nullptr;
} // namespace

DebugLog::DebugLog(const QString &folder)
{
    const QDir directory(folder);
    directory.mkpath(".");
    const QString path = directory.filePath("workbench.log"), older = directory.filePath("workbench.1.log");
    QFile::remove(older);
    QFile::rename(path, older);         // the last run is often the interesting one
    s_file.setFileName(path);
    if (!s_file.open(QIODevice::WriteOnly | QIODevice::Text))
        qWarning("cannot write %s", qPrintable(path));
    setFolderVariable(QDir::toNativeSeparators(directory.absolutePath()));
    QLoggingCategory::setFilterRules("fem3d.*=true");
    s_next = m_previous = qInstallMessageHandler(write);
}

DebugLog::~DebugLog()
{
    qInstallMessageHandler(m_previous);
    QLoggingCategory::setFilterRules({});
    setFolderVariable({});
    const QMutexLocker lock(&s_mutex);
    s_file.close();
}

void DebugLog::write(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    {
        const QMutexLocker lock(&s_mutex);
        if (s_file.isOpen()) {
            const QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz ") + qFormatLogMessage(type, context, message);
            s_file.write(line.toUtf8() + '\n');
            s_file.flush();             // the end of the file matters most if the program crashes
        }
    }
    if (s_next)
        s_next(type, context, message);
}
