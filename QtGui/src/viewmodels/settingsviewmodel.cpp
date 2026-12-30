#include "settingsviewmodel.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#include <algorithm>

using namespace workbench;

namespace {
constexpr int kMinChatFontSize = 11;
constexpr int kMaxChatFontSize = 24;
constexpr int kDefaultChatFontSize = 14;
} // namespace

static_assert(int(LlamaServer::State::Loading) == SettingsViewModel::Starting && int(LlamaServer::State::Ready) == SettingsViewModel::Ready
              && int(LlamaServer::State::Failed) == SettingsViewModel::Failed);
static_assert(int(SolverClient::State::Connecting) == SettingsViewModel::Starting && int(SolverClient::State::Ready) == SettingsViewModel::Ready
              && int(SolverClient::State::Failed) == SettingsViewModel::Failed);

SettingsViewModel::SettingsViewModel(SolverClient &solver, LlamaServer &llama, QObject *parent)
    : QObject(parent), m_solver(solver), m_llama(llama)
{
    m_llama.m_onStateChanged = [this] { emit llmChanged(); };
    m_solver.m_callbacks.m_onStateChanged = [this] { emit solverChanged(); };
    const auto servers = findLlamaServers(QDir::homePath().toStdString());
    if (!servers.empty())
        m_defaultServer = QString::fromStdString(servers.front());
    findModels();
}

void SettingsViewModel::findModels()
{
    m_models.clear();
    for (const ModelFile &model : workbench::findModels(QDir::homePath().toStdString()))
        m_models << QVariantMap{{"name", QString::fromStdString(model.m_name)}, {"path", QString::fromStdString(model.m_path)},
                                {"size", tr("%1 GB").arg(double(model.m_bytes) / 1e9, 0, 'f', 1)}};
    emit modelsChanged();
}

void SettingsViewModel::loadModel()
{
    LlamaOptions options;
    options.m_serverPath = serverPath().toStdString();
    options.m_modelPath = modelPath().toStdString();
    options.m_contextSize = contextSize();
    options.m_thinking = thinking();
    m_llama.start(options);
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
    for (const QVariant &model : m_models)
        if (model.toMap().value("path") == modelPath())
            return model.toMap().value("name").toString();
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
int SettingsViewModel::chatFontSize() const
{
    return std::clamp(m_settings.value("ui/chatFontSize", kDefaultChatFontSize).toInt(), kMinChatFontSize, kMaxChatFontSize);
}
void SettingsViewModel::setChatFontSize(int pixels)
{
    store("ui/chatFontSize", std::clamp(pixels, kMinChatFontSize, kMaxChatFontSize));
}
void SettingsViewModel::adjustChatFontSize(int delta) { setChatFontSize(chatFontSize() + delta); }
QString SettingsViewModel::solverRoot() const
{
    return QString::fromStdString(findProjectRoot(m_settings.value("solver/root").toString().toStdString(),
                                                  QCoreApplication::applicationDirPath().toStdString()));
}
void SettingsViewModel::setSolverRoot(const QString &path) { store("solver/root", path); }
QString SettingsViewModel::python() const { return m_settings.value("solver/python").toString(); }
void SettingsViewModel::setPython(const QString &path) { store("solver/python", path); }
