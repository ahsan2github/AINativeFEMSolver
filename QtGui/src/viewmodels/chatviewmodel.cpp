#include "chatviewmodel.h"

#include "workbench/form.h"

using namespace workbench;

ChatViewModel::ChatViewModel(SolverClient &solver, LlamaServer &llama, QObject *parent)
    : QAbstractListModel(parent), m_solver(solver), m_llama(llama)
{
    m_solver.m_callbacks.m_onThinking = [this](const std::string &) { setThinking(true); };
    m_solver.m_callbacks.m_onText = [this](const std::string &piece) {
        setThinking(false);
        if (m_items.isEmpty() || m_items.last().m_kind != Assistant || m_items.last().m_finished)
            append({Assistant, {}, {}, false});
        m_items.last().m_text += QString::fromStdString(piece);
        changed(int(m_items.size()) - 1);
    };
    m_solver.m_callbacks.m_onToolStarted = [this](const std::string &tool, const std::string &arguments) {
        setThinking(false);
        if (!m_items.isEmpty())
            m_items.last().m_finished = true;
        append({Tool, QString::fromStdString(readableName(tool)), QString::fromStdString(arguments), false});
    };
    m_solver.m_callbacks.m_onToolFinished = [this](const std::string &, const ToolResult &result) {
        Item &item = m_items.last();
        item.m_finished = true;
        item.m_failed = !result.m_ok;
        QString reply;
        if (result.m_ok) {
            for (const ResultRow &row : resultRows(result.m_data))
                reply += "\n" + QString::fromStdString(row.m_label + ": " + row.m_value);
        } else {
            reply = "\n" + QString::fromStdString(result.m_text);
        }
        item.m_detail += "\n" + reply;
        changed(int(m_items.size()) - 1);
    };
    m_solver.m_callbacks.m_onChatFinished = [this](const std::string &error) {
        setThinking(false);
        if (!m_items.isEmpty()) {
            m_items.last().m_finished = true;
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
    m_solver.sendChat(m_llama.endpoint(), text.trimmed().toStdString());
    emit runningChanged();
}

void ChatViewModel::stop() { m_solver.stopChat(); }

void ChatViewModel::clear()
{
    m_solver.clearChat();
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
    case KindRole: return item.m_kind;
    case TextRole: return item.m_text;
    case DetailRole: return item.m_detail;
    case FinishedRole: return item.m_finished;
    case FailedRole: return item.m_failed;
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
