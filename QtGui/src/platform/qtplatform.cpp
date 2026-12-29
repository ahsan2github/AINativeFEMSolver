#include "qtplatform.h"

#include "debuglog.h"

#include <QDir>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcess>
#include <QTcpServer>
#include <QTimer>

#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace workbench;

namespace {

class QtProcess final : public IProcess
{
public:
    explicit QtProcess(void *job) : m_job(job) {}
    ~QtProcess() override { QtProcess::stop(); }

    void start(const ProcessSpec &spec) override
    {
        m_process = new QProcess;
        QObject::connect(m_process, &QProcess::readyReadStandardOutput, m_process,
                         [this] { read(m_output, m_process->readAllStandardOutput(), m_onOutputLine); });
        QObject::connect(m_process, &QProcess::readyReadStandardError, m_process,
                         [this] { read(m_errors, m_process->readAllStandardError(), [this](const std::string &line) {
                             qCInfo(processLog).noquote() << m_name << "wrote:" << QString::fromStdString(line);
                             if (const auto call = m_onErrorLine)
                                 call(line);
                         }); });
        QObject::connect(m_process, &QProcess::finished, m_process, [this](int code, QProcess::ExitStatus status) {
            exited(status == QProcess::CrashExit ? "it crashed" : "it ended with exit code " + std::to_string(code));
        });
        QObject::connect(m_process, &QProcess::errorOccurred, m_process, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)       // arrives inside start(); the port promises otherwise
                QTimer::singleShot(0, m_process, [this] { exited(m_process->errorString().toStdString()); });
        });
        QObject::connect(m_process, &QProcess::started, m_process, [this] { joinJob(); });

        m_name = QString::fromStdString(spec.m_program).section('/', -1).section('\\', -1);
        qCInfo(processLog).noquote() << "starting" << spec.m_program.c_str();       // not the arguments: they have the API key

        QStringList arguments;
        for (const std::string &argument : spec.m_arguments)
            arguments << QString::fromStdString(argument);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        QStringList path;
        for (const std::string &folder : spec.m_extraPath)
            path << QDir::toNativeSeparators(QString::fromStdString(folder));
        if (!path.isEmpty())
            environment.insert("PATH", path.join(QDir::listSeparator()) + QDir::listSeparator() + environment.value("PATH"));
        m_process->setProcessEnvironment(environment);
        if (!spec.m_workingDirectory.empty())
            m_process->setWorkingDirectory(QString::fromStdString(spec.m_workingDirectory));
        m_process->start(QString::fromStdString(spec.m_program), arguments);
    }

    void writeLine(const std::string &line) override
    {
        if (m_process)
            m_process->write(QByteArray::fromStdString(line) + '\n');
    }

    void stop() override
    {
        if (!m_process)
            return;
        QProcess *process = std::exchange(m_process, nullptr);
        process->disconnect();
        qCInfo(processLog).noquote() << "stopping" << m_name;
        if (process->state() != QProcess::NotRunning) {
            process->closeWriteChannel();               // how the solver process is asked to end
            if (!process->waitForFinished(200)) {
                process->kill();
                process->waitForFinished(1000);
            }
        }
        process->deleteLater();
    }

private:
    using LineHandler = std::function<void(const std::string &)>;

    void read(QByteArray &buffer, const QByteArray &bytes, const LineHandler &handler)
    {
        buffer += bytes;
        const LineHandler call = handler;
        for (qsizetype end; m_process && (end = buffer.indexOf('\n')) >= 0;) {     // the handler may stop us
            const std::string line = buffer.left(end).trimmed().toStdString();
            buffer.remove(0, end + 1);
            if (call && !line.empty())
                call(line);
        }
    }

    void exited(const std::string &reason)
    {
        qCWarning(processLog).noquote() << m_name << "has ended:" << QString::fromStdString(reason);
        const auto call = m_onExit;
        if (call)
            call(reason);
    }

    void joinJob()
    {
#ifdef Q_OS_WIN
        if (HANDLE process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(m_process->processId()))) {
            AssignProcessToJobObject(static_cast<HANDLE>(m_job), process);
            CloseHandle(process);
        }
#endif
    }

    void *m_job;
    QProcess *m_process = nullptr;
    QString m_name;                     // for the log
    QByteArray m_output, m_errors;
};

class QtHttpCall final : public IHttpCall
{
public:
    QtHttpCall(QNetworkReply *reply, HttpHandlers handlers) : m_reply(reply)
    {
        // The handlers may destroy this object, so the lambdas use nothing of it after calling them.
        QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, onData = handlers.m_onData] {
            const QByteArray bytes = reply->readAll();
            if (onData)
                onData(bytes.toStdString());
        });
        QObject::connect(reply, &QNetworkReply::finished, reply, [this, reply, onDone = handlers.m_onDone] {
            m_reply = nullptr;
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const bool failed = reply->error() != QNetworkReply::NoError;
            const auto call = onDone;
            if (call)
                call(status, failed ? reply->errorString().toStdString() : std::string());
        });
    }
    ~QtHttpCall() override
    {
        if (!m_reply)
            return;
        m_reply->disconnect();
        m_reply->abort();
        m_reply->deleteLater();
    }

private:
    QNetworkReply *m_reply;
};

} // namespace

QtPlatform::QtPlatform(QObject *parent) : QObject(parent)
{
    m_network.setProxy(QNetworkProxy::NoProxy);         // everything the core talks to runs on this computer
#ifdef Q_OS_WIN
    m_job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(static_cast<HANDLE>(m_job), JobObjectExtendedLimitInformation, &limits, sizeof limits);
#endif
}

QtPlatform::~QtPlatform()
{
#ifdef Q_OS_WIN
    CloseHandle(static_cast<HANDLE>(m_job));
#endif
}

std::unique_ptr<IProcess> QtPlatform::createProcess() { return std::make_unique<QtProcess>(m_job); }

std::unique_ptr<IHttpCall> QtPlatform::send(const HttpRequest &request, HttpHandlers handlers)
{
    QNetworkRequest networkRequest{QUrl(QString::fromStdString(request.m_url))};
    networkRequest.setTransferTimeout(std::chrono::milliseconds(0));     // a model may think for minutes before the first byte
    for (const auto &[name, value] : request.m_headers)
        networkRequest.setRawHeader(QByteArray::fromStdString(name), QByteArray::fromStdString(value));
    QNetworkReply *reply = m_network.sendCustomRequest(networkRequest, QByteArray::fromStdString(request.m_method),
                                                       QByteArray::fromStdString(request.m_body));
    return std::make_unique<QtHttpCall>(reply, std::move(handlers));
}

void QtPlatform::runLater(int milliseconds, std::function<void()> task)
{
    QTimer::singleShot(milliseconds, this, std::move(task));
}

int QtPlatform::freeTcpPort()
{
    QTcpServer server;
    server.listen(QHostAddress::LocalHost, 0);
    return server.serverPort();
}
