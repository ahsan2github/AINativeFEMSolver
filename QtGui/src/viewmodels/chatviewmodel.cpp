#include "chatviewmodel.h"

#include "workbench/form.h"

using namespace workbench;

ChatViewModel::ChatViewModel(Agent &agent, LlamaServer &llama, QObject *parent)
    : QAbstractListModel(parent), m_agent(agent), m_llama(llama)
{
    m_agent.onThinking = [this](const std::string &) { setThinking(true); };
    m_agent.onText = [this](const std::string &piece) {
        setThinking(false);
        if (m_items.isEmpty() || m_items.last().kind != Assistant || m_items.last().finished)
            append({Assistant, {}, {}, false});
        m_items.last().text += QString::fromStdString(piece);
        changed(int(m_items.size()) - 1);
    };
    m_agent.onToolStarted = [this](const std::string &tool, const std::string &arguments) {
        setThinking(false);
        if (!m_items.isEmpty())
            m_items.last().finished = true;
        append({Tool, QString::fromStdString(readableName(tool)), QString::fromStdString(arguments), false});
    };
    m_agent.onToolFinished = [this](const std::string &, const ToolResult &result) {
        Item &item = m_items.last();
        item.finished = true;
        item.failed = !result.ok;
        QString reply;
        if (result.ok) {
            for (const ResultRow &row : resultRows(result.data))
                reply += "\n" + QString::fromStdString(row.label + ": " + row.value);
        } else {
            reply = "\n" + QString::fromStdString(result.text);
        }
        item.detail += "\n" + reply;
        changed(int(m_items.size()) - 1);
    };
    m_agent.onFinished = [this](const std::string &error) {
        setThinking(false);
        if (!m_items.isEmpty()) {
            m_items.last().finished = true;
            changed(int(m_items.size()) - 1);
        }
        if (!error.empty())
            append({Error, QString::fromStdString(error), {}});
        emit runningChanged();
    };
}

void ChatViewModel::send(const QString &text)
{
    if (running() || text.trimmed().isEmpty() || m_llama.state() != LlamaServer::State::Ready)
        return;
    append({User, text.trimmed(), {}});
    setThinking(true);
    m_agent.send(m_llama.endpoint(), text.trimmed().toStdString());
    emit runningChanged();
}

void ChatViewModel::stop() { m_agent.stop(); }

void ChatViewModel::clear()
{
    m_agent.clear();
    beginResetModel();
    m_items.clear();
    endResetModel();
}

int ChatViewModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_items.size()); }

QVariant ChatViewModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Item &item = m_items[index.row()];
    switch (role) {
    case KindRole: return item.kind;
    case TextRole: return item.text;
    case DetailRole: return item.detail;
    case FinishedRole: return item.finished;
    case FailedRole: return item.failed;
    default: return {};
    }
}

QHash<int, QByteArray> ChatViewModel::roleNames() const
{
    return {{KindRole, "kind"}, {TextRole, "text"}, {DetailRole, "detail"}, {FinishedRole, "finished"}, {FailedRole, "failed"}};
}

void ChatViewModel::append(Item item)
{
    beginInsertRows({}, int(m_items.size()), int(m_items.size()));
    m_items.append(std::move(item));
    endInsertRows();
}

void ChatViewModel::changed(int row) { emit dataChanged(index(row), index(row)); }

void ChatViewModel::setThinking(bool on)
{
    if (m_thinking == on)
        return;
    m_thinking = on;
    emit thinkingChanged();
}
