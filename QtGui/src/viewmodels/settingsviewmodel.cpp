#include "settingsviewmodel.h"

#include <QDir>
#include <QFileInfo>

using namespace workbench;

static_assert(int(LlamaServer::State::Loading) == SettingsViewModel::Starting && int(LlamaServer::State::Ready) == SettingsViewModel::Ready
              && int(LlamaServer::State::Failed) == SettingsViewModel::Failed);
static_assert(int(SolverService::State::Connecting) == SettingsViewModel::Starting && int(SolverService::State::Ready) == SettingsViewModel::Ready
              && int(SolverService::State::Failed) == SettingsViewModel::Failed);

SettingsViewModel::SettingsViewModel(SolverService &solver, LlamaServer &llama, QObject *parent)
    : QObject(parent), m_solver(solver), m_llama(llama)
{
    m_llama.onStateChanged = [this] { emit llmChanged(); };
    m_solver.onStateChanged = [this] { emit solverChanged(); };
    const auto servers = findLlamaServers(QDir::homePath().toStdString());
    if (!servers.empty())
        m_defaultServer = QString::fromStdString(servers.front());
    findModels();
}

void SettingsViewModel::findModels()
{
    m_models.clear();
    for (const ModelFile &m : workbench::findModels(QDir::homePath().toStdString()))
        m_models << QVariantMap{{"name", QString::fromStdString(m.name)}, {"path", QString::fromStdString(m.path)},
                                {"size", tr("%1 GB").arg(double(m.bytes) / 1e9, 0, 'f', 1)}};
    emit modelsChanged();
}

void SettingsViewModel::loadModel()
{
    LlamaOptions o;
    o.serverPath = serverPath().toStdString();
    o.modelPath = modelPath().toStdString();
    o.contextSize = contextSize();
    o.thinking = thinking();
    m_llama.start(o);
}

void SettingsViewModel::unloadModel() { m_llama.stop(); }

void SettingsViewModel::startSolver() { m_solver.start(solverServer(solverRoot().toStdString(), python().toStdString())); }

void SettingsViewModel::store(const QString &key, const QVariant &value)
{
    if (m_settings.value(key) == value)
        return;
    m_settings.setValue(key, value);
    emit settingsChanged();
}

QString SettingsViewModel::modelPath() const { return m_settings.value("llm/model").toString(); }
void SettingsViewModel::setModelPath(const QString &path) { store("llm/model", path); }
QString SettingsViewModel::modelName() const
{
    for (const QVariant &m : m_models)
        if (m.toMap().value("path") == modelPath())
            return m.toMap().value("name").toString();
    return QFileInfo(modelPath()).completeBaseName();
}

QString SettingsViewModel::serverPath() const
{
    // LM Studio removes old versions when it updates, so a stored path can disappear.
    const QString stored = m_settings.value("llm/server").toString();
    return QFileInfo::exists(stored) ? stored : m_defaultServer;
}
void SettingsViewModel::setServerPath(const QString &path) { store("llm/server", path); }

int SettingsViewModel::contextSize() const { return m_settings.value("llm/contextSize", 32768).toInt(); }
void SettingsViewModel::setContextSize(int tokens) { store("llm/contextSize", tokens); }
bool SettingsViewModel::thinking() const { return m_settings.value("llm/thinking", true).toBool(); }
void SettingsViewModel::setThinking(bool on) { store("llm/thinking", on); }
QString SettingsViewModel::solverRoot() const { return m_settings.value("solver/root", QStringLiteral(FEM3D_ROOT)).toString(); }
void SettingsViewModel::setSolverRoot(const QString &path) { store("solver/root", path); }
QString SettingsViewModel::python() const { return m_settings.value("solver/python").toString(); }
void SettingsViewModel::setPython(const QString &path) { store("solver/python", path); }
