#pragma once
#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

#include "workbench/solver_client.h"
#include "workbench/llama_server.h"

// The conversation, as a list for a ListView.
class ChatViewModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in C++")
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool thinking READ thinking NOTIFY thinkingChanged)

public:
    enum Kind { User, Assistant, Tool, Error };
    Q_ENUM(Kind)
    enum Role { KindRole = Qt::UserRole + 1, TextRole, DetailRole, FinishedRole, FailedRole };

    ChatViewModel(workbench::SolverClient &solver, workbench::LlamaServer &llama, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool running() const { return m_solver.chatRunning(); }
    bool thinking() const { return m_thinking; }

    Q_INVOKABLE void send(const QString &text);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clear();

signals:
    void runningChanged();
    void thinkingChanged();

private:
    struct Item {
        Kind m_kind;
        QString m_text;
        QString m_detail;
        bool m_finished = true;
        bool m_failed = false;
    };
    void append(Item item);
    void changed(int row);
    void setThinking(bool on);

    workbench::SolverClient &m_solver;
    workbench::LlamaServer &m_llama;
    QList<Item> m_items;
    bool m_thinking = false;
};
