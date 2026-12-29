#include "commandsviewmodel.h"

#include <QTime>

using namespace workbench;

namespace {
QString q(const std::string &text) { return QString::fromStdString(text); }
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

CommandsViewModel::CommandsViewModel(SolverClient &solver, QObject *parent) : QObject(parent), m_solver(solver)
{
    m_solver.m_callbacks.m_onBusyChanged = [this] { emit busyChanged(); };
    m_solver.m_callbacks.m_onProgress = [this] { emit progressChanged(); };
    m_solver.m_callbacks.m_onActivity = [this](const Activity &activity) { addActivity(activity); };
    m_solver.m_callbacks.m_onModelChanged = [this] {
        updateFields();                     // the surface names may be different now
        emit modelChanged();
    };
}

QVariantList CommandsViewModel::menus() const
{
    QVariantList list;
    for (const Menu &menu : workbench::menus())
        list << q(menu.m_label);
    return list;
}

QVariantList CommandsViewModel::groups() const
{
    QVariantList list;
    for (const CommandGroup &group : menuAt(m_menu).m_groups) {
        QVariantList commands;
        for (const Command &command : group.m_commands)
            commands << QVariantMap{{"label", q(command.m_label)}, {"planned", command.m_kind == CommandKind::Planned}};
        list << QVariantMap{{"label", q(group.m_label)}, {"commands", commands}};
    }
    return list;
}

QString CommandsViewModel::note() const { return q(menuAt(m_menu).m_note); }

QString CommandsViewModel::page() const
{
    if (m_command.m_label.empty())
        return {};
    return m_command.m_kind == CommandKind::Page ? q(m_command.m_target) : QStringLiteral("form");
}

QString CommandsViewModel::description() const
{
    if (m_command.m_kind != CommandKind::Tool || m_command.m_target.empty())
        return {};
    const ToolDefinition tool = m_solver.tool(m_command.m_target);
    return tool.m_name.empty() ? tr("The solver is not connected. See Settings, Solver Connection.") : q(tool.m_description);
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
    const auto &groups = menuAt(m_menu).m_groups;
    if (group < 0 || group >= int(groups.size()) || command < 0 || command >= int(groups[std::size_t(group)].m_commands.size()))
        return;
    const Command &selected = groups[std::size_t(group)].m_commands[std::size_t(command)];
    if (selected.m_kind == CommandKind::Planned)
        return;
    m_command = selected;
    m_errors.clear();
    updateFields();
    emit errorsChanged();
    emit commandChanged();
    if (selected.m_kind == CommandKind::Tool && m_fields.empty() && m_solver.tool(selected.m_target).m_readOnly)
        run();                              // a check without inputs: the click is the whole question
}

void CommandsViewModel::updateFields()
{
    m_fields.clear();
    if (m_command.m_kind == CommandKind::Tool && !m_command.m_target.empty())
        m_fields = formFields(m_solver.tool(m_command.m_target));
    QVariantList list;
    for (const FormField &field : m_fields) {
        QStringList choices;
        for (const std::string &choice : field.m_choices)
            choices << q(choice);
        list << QVariantMap{{"name", q(field.m_name)}, {"label", q(field.m_label)}, {"description", q(field.m_description)},
                            {"kind", kindName(field.m_kind)}, {"required", field.m_required}, {"defaultText", q(field.m_defaultText)},
                            {"choices", choices}, {"picksFile", m_command.m_picksFile && field.m_name == "path"}};
    }
    if (list == m_fieldList)
        return;                             // do not rebuild the form under the user's cursor
    m_fieldList = list;
    emit fieldsChanged();
}

QString CommandsViewModel::value(const QString &field) const
{
    const QVariantMap typed = m_values.value(q(m_command.m_target));
    if (typed.contains(field))
        return typed.value(field).toString();
    for (const FormField &formField : m_fields)
        if (q(formField.m_name) == field)
            return q(formField.m_defaultText);
    return {};
}

void CommandsViewModel::setValue(const QString &field, const QString &text)
{
    m_values[q(m_command.m_target)][field] = text;
    if (m_errors.remove(field))
        emit errorsChanged();
}

void CommandsViewModel::run()
{
    if (m_command.m_kind != CommandKind::Tool || m_command.m_target.empty())
        return;
    std::map<std::string, std::string> text;
    for (const FormField &field : m_fields)
        text[field.m_name] = value(q(field.m_name)).toStdString();
    const FormResult form = readForm(m_fields, text);
    m_errors.clear();
    for (const auto &[field, error] : form.m_errors)
        m_errors.insert(q(field), q(error));
    emit errorsChanged();
    if (form.ok())
        m_solver.run(m_command.m_target, form.m_arguments);
}

void CommandsViewModel::solverChanged()
{
    updateFields();
    emit commandChanged();
    emit modelChanged();
}

void CommandsViewModel::addActivity(const Activity &activity)
{
    QVariantList rows;
    if (activity.m_result.m_ok) {
        for (const ResultRow &row : resultRows(activity.m_result.m_data))
            rows << QVariantMap{{"label", q(row.m_label)}, {"value", q(row.m_value)}};
    } else {
        rows << QVariantMap{{"label", tr("Error")}, {"value", q(activity.m_result.m_text)}};
    }
    m_activities.prepend(QVariantMap{{"title", q(readableName(activity.m_tool))}, {"arguments", q(activity.m_arguments.dump())},
                                     {"byAssistant", activity.m_origin == Origin::Assistant}, {"ok", activity.m_result.m_ok},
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
    if (m_solver.state() != SolverClient::State::Ready)
        return {};
    const Json &model = m_solver.model();
    if (!model.is_object())
        return tr("No mesh yet");
    return q(model.value("mesh", std::string())) + tr(" elements, %1 nodes").arg(model.value("nodes", 0LL));
}
