#include "commandsviewmodel.h"

#include <QTime>

using namespace workbench;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
const Menu &menuAt(int index) { return workbench::menus()[std::size_t(index)]; }

QString kindName(FieldKind kind)
{
    switch (kind) {
    case FieldKind::Boolean: return QStringLiteral("boolean");
    case FieldKind::Choice: return QStringLiteral("choice");
    default: return QStringLiteral("text");
    }
}
} // namespace

CommandsViewModel::CommandsViewModel(SolverService &solver, QObject *parent) : QObject(parent), m_solver(solver)
{
    m_solver.onBusyChanged = [this] { emit busyChanged(); };
    m_solver.onActivity = [this](const Activity &a) { addActivity(a); };
    m_solver.onModelChanged = [this] {
        updateFields();                     // the surface names may be different now
        emit modelChanged();
    };
}

QVariantList CommandsViewModel::menus() const
{
    QVariantList list;
    for (const Menu &m : workbench::menus())
        list << q(m.label);
    return list;
}

QVariantList CommandsViewModel::groups() const
{
    QVariantList list;
    for (const CommandGroup &g : menuAt(m_menu).groups) {
        QVariantList commands;
        for (const Command &c : g.commands)
            commands << QVariantMap{{"label", q(c.label)}, {"planned", c.kind == CommandKind::Planned}};
        list << QVariantMap{{"label", q(g.label)}, {"commands", commands}};
    }
    return list;
}

QString CommandsViewModel::note() const { return q(menuAt(m_menu).note); }

QString CommandsViewModel::page() const
{
    if (m_command.label.empty())
        return {};
    return m_command.kind == CommandKind::Page ? q(m_command.target) : QStringLiteral("form");
}

QString CommandsViewModel::description() const
{
    if (m_command.kind != CommandKind::Tool || m_command.target.empty())
        return {};
    const ToolDefinition tool = m_solver.tool(m_command.target);
    return tool.name.empty() ? tr("The solver is not connected. See Settings, Solver Connection.") : q(tool.description);
}

void CommandsViewModel::selectMenu(int index)
{
    if (index < 0 || index >= int(workbench::menus().size()) || index == m_menu)
        return;
    m_menu = index;
    m_command = {};
    updateFields();
    emit tabsChanged();
    emit commandChanged();
}

void CommandsViewModel::selectCommand(int group, int command)
{
    const auto &groups = menuAt(m_menu).groups;
    if (group < 0 || group >= int(groups.size()) || command < 0 || command >= int(groups[std::size_t(group)].commands.size()))
        return;
    const Command &selected = groups[std::size_t(group)].commands[std::size_t(command)];
    if (selected.kind == CommandKind::Planned)
        return;
    m_command = selected;
    m_errors.clear();
    updateFields();
    emit errorsChanged();
    emit commandChanged();
    if (selected.kind == CommandKind::Tool && m_fields.empty() && m_solver.tool(selected.target).readOnly)
        run();                              // a check without inputs: the click is the whole question
}

void CommandsViewModel::updateFields()
{
    m_fields.clear();
    if (m_command.kind == CommandKind::Tool && !m_command.target.empty())
        m_fields = formFields(m_solver.tool(m_command.target));
    QVariantList list;
    for (const FormField &f : m_fields) {
        QStringList choices;
        for (const std::string &c : f.choices)
            choices << q(c);
        list << QVariantMap{{"name", q(f.name)}, {"label", q(f.label)}, {"description", q(f.description)},
                            {"kind", kindName(f.kind)}, {"required", f.required}, {"defaultText", q(f.defaultText)},
                            {"choices", choices}, {"picksFile", m_command.picksFile && f.name == "path"}};
    }
    if (list == m_fieldList)
        return;                             // do not rebuild the form under the user's cursor
    m_fieldList = list;
    emit fieldsChanged();
}

QString CommandsViewModel::value(const QString &field) const
{
    const QVariantMap typed = m_values.value(q(m_command.target));
    if (typed.contains(field))
        return typed.value(field).toString();
    for (const FormField &f : m_fields)
        if (q(f.name) == field)
            return q(f.defaultText);
    return {};
}

void CommandsViewModel::setValue(const QString &field, const QString &text)
{
    m_values[q(m_command.target)][field] = text;
    if (m_errors.remove(field))
        emit errorsChanged();
}

void CommandsViewModel::run()
{
    if (m_command.kind != CommandKind::Tool || m_command.target.empty())
        return;
    std::map<std::string, std::string> text;
    for (const FormField &f : m_fields)
        text[f.name] = value(q(f.name)).toStdString();
    const FormResult form = readForm(m_fields, text);
    m_errors.clear();
    for (const auto &[field, error] : form.errors)
        m_errors.insert(q(field), q(error));
    emit errorsChanged();
    if (form.ok())
        m_solver.run(m_command.target, form.arguments, Origin::User);
}

void CommandsViewModel::solverChanged()
{
    updateFields();
    emit commandChanged();
    emit modelChanged();
}

void CommandsViewModel::addActivity(const Activity &a)
{
    QVariantList rows;
    if (a.result.ok) {
        for (const ResultRow &row : resultRows(a.result.data))
            rows << QVariantMap{{"label", q(row.label)}, {"value", q(row.value)}};
    } else {
        rows << QVariantMap{{"label", tr("Error")}, {"value", q(a.result.text)}};
    }
    m_activities.prepend(QVariantMap{{"title", q(readableName(a.tool))}, {"arguments", q(a.arguments.dump())},
                                     {"byAssistant", a.origin == Origin::Assistant}, {"ok", a.result.ok},
                                     {"time", QTime::currentTime().toString("HH:mm:ss")}, {"rows", rows}});
    m_shown = 0;
    emit activitiesChanged();
    emit shownActivityChanged();
}

void CommandsViewModel::setShownActivity(int row)
{
    if (row < 0 || row >= m_activities.size() || row == m_shown)
        return;
    m_shown = row;
    emit shownActivityChanged();
}

QVariantList CommandsViewModel::results() const
{
    return m_activities.isEmpty() ? QVariantList() : m_activities[m_shown].toMap().value("rows").toList();
}

QString CommandsViewModel::modelSummary() const
{
    if (m_solver.state() != SolverService::State::Ready)
        return {};
    const Json &m = m_solver.model();
    if (!m.is_object())
        return tr("No mesh yet");
    return q(m.value("mesh", std::string())) + tr(" elements, %1 nodes").arg(m.value("nodes", 0LL));
}
