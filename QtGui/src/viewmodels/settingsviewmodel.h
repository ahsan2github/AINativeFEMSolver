#pragma once
#include <QObject>
#include <QSettings>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include "workbench/llama_server.h"
#include "workbench/solver_client.h"

// The two background programs (solver server and llama-server) and the settings they are started with.
class SettingsViewModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in C++")
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
    Q_PROPERTY(QString modelPath READ modelPath WRITE setModelPath NOTIFY settingsChanged)
    Q_PROPERTY(QString modelName READ modelName NOTIFY settingsChanged)
    Q_PROPERTY(QString serverPath READ serverPath WRITE setServerPath NOTIFY settingsChanged)
    Q_PROPERTY(int contextSize READ contextSize WRITE setContextSize NOTIFY settingsChanged)
    Q_PROPERTY(bool thinking READ thinking WRITE setThinking NOTIFY settingsChanged)
    Q_PROPERTY(int chatFontSize READ chatFontSize WRITE setChatFontSize NOTIFY settingsChanged)
    Q_PROPERTY(QString solverRoot READ solverRoot WRITE setSolverRoot NOTIFY settingsChanged)
    Q_PROPERTY(QString python READ python WRITE setPython NOTIFY settingsChanged)
    Q_PROPERTY(State llmState READ llmState NOTIFY llmChanged)
    Q_PROPERTY(QString llmMessage READ llmMessage NOTIFY llmChanged)
    Q_PROPERTY(State solverState READ solverState NOTIFY solverChanged)
    Q_PROPERTY(QString solverMessage READ solverMessage NOTIFY solverChanged)

public:
    enum State { Stopped, Starting, Ready, Failed };
    Q_ENUM(State)

    SettingsViewModel(workbench::SolverClient &solver, workbench::LlamaServer &llama, QObject *parent = nullptr);

    QVariantList models() const { return m_models; }
    QString modelPath() const;
    void setModelPath(const QString &path);
    QString modelName() const;
    QString serverPath() const;
    void setServerPath(const QString &path);
    int contextSize() const;
    void setContextSize(int tokens);
    bool thinking() const;
    void setThinking(bool on);
    int chatFontSize() const;
    void setChatFontSize(int pixels);
    QString solverRoot() const;
    void setSolverRoot(const QString &path);
    QString python() const;
    void setPython(const QString &path);
    State llmState() const { return State(m_llama.state()); }
    QString llmMessage() const { return QString::fromStdString(m_llama.message()); }
    State solverState() const { return State(m_solver.state()); }
    QString solverMessage() const { return QString::fromStdString(m_solver.message()); }

    Q_INVOKABLE void findModels();
    Q_INVOKABLE void loadModel();
    Q_INVOKABLE void unloadModel();
    Q_INVOKABLE void startSolver();
    Q_INVOKABLE void adjustChatFontSize(int delta);

signals:
    void modelsChanged();
    void settingsChanged();
    void llmChanged();
    void solverChanged();

private:
    void store(const QString &key, const QVariant &value);

    workbench::SolverClient &m_solver;
    workbench::LlamaServer &m_llama;
    QSettings m_settings;
    QVariantList m_models;
    QString m_defaultServer;
};

// Turns what a file dialog returns into a path.
class Paths : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit Paths(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE QString fromUrl(const QUrl &url) const { return url.toLocalFile(); }
};
