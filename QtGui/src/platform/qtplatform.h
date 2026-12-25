#pragma once
// The core's ports (workbench/ports.h) implemented with Qt. The only place that touches processes and the network.
#include <QNetworkAccessManager>
#include <QObject>

#include "workbench/ports.h"

class QtPlatform final : public QObject, public workbench::IPlatform
{
    Q_OBJECT
public:
    explicit QtPlatform(QObject *parent = nullptr);
    ~QtPlatform() override;

    std::unique_ptr<workbench::IProcess> createProcess() override;
    std::unique_ptr<workbench::IHttpCall> send(const workbench::HttpRequest &request,
                                               workbench::HttpHandlers handlers) override;
    void runLater(int milliseconds, std::function<void()> task) override;
    int freeTcpPort() override;

private:
    QNetworkAccessManager m_network;
    void *m_job = nullptr;      // Windows job object: ends the child processes even if this program crashes
};
