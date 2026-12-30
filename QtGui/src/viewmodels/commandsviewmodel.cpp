#include "commandsviewmodel.h"

#include <QDesktopServices>
#include <QTime>
#include <QUrl>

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
        emit tabsChanged();                 // updates action button tooltips such as Result Directory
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
        for (const Command &command : group.m_commands) {
            const bool isResultsDir = command.m_kind == CommandKind::Action && command.m_target == "open_results_folder";
            commands << QVariantMap{{"label", q(command.m_label)}, {"planned", command.m_kind == CommandKind::Planned},
                                    {"tooltip", isResultsDir ? resultsFolder() : QString()}};
        }
        list << QVariantMap{{"label", q(group.m_label)}, {"commands", commands}};
    }
    return list;
}

QString CommandsViewModel::note() const { return m_menuOpen ? q(menuAt(m_menu).m_note) : QString(); }

QString CommandsViewModel::page() const
{
    if (m_command.m_label.empty())
        return {};
    if (m_command.m_kind == CommandKind::Page)
        return q(m_command.m_target);
    if (m_command.m_target == "define_surface")
        return QStringLiteral("define_surface");
    return QStringLiteral("form");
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
    if (index < 0 || index >= int(workbench::menus().size()))
        return;
    const bool changed = index != m_menu;
    if (!changed && m_menuOpen)
        return;
    m_menu = index;
    m_menuOpen = true;
    if (changed) {
        m_command = {};
        updateFields();
    }
    emit tabsChanged();
    if (changed)
        emit commandChanged();
}

void CommandsViewModel::toggleMenu(int index)
{
    if (index < 0 || index >= int(workbench::menus().size()))
        return;
    if (m_menuOpen && index == m_menu) {
        m_menuOpen = false;
        emit tabsChanged();
        return;
    }
    selectMenu(index);
}

void CommandsViewModel::selectCommand(int group, int command)
{
    const auto &groups = menuAt(m_menu).m_groups;
    if (group < 0 || group >= int(groups.size()) || command < 0 || command >= int(groups[std::size_t(group)].m_commands.size()))
        return;
    const Command &selected = groups[std::size_t(group)].m_commands[std::size_t(command)];
    if (selected.m_kind == CommandKind::Planned)
        return;
    if (selected.m_kind == CommandKind::Action) {
        if (selected.m_target == "open_results_folder")
            openResultsFolder();
        return;
    }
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

void CommandsViewModel::defineCadSurface(const QString &name, const QVariantList &faces)
{
    const QString cleaned = name.trimmed();
    m_errors.clear();
    if (cleaned.isEmpty()) {
        m_errors.insert(QStringLiteral("name"), tr("Required"));
    } else {
        const std::string raw = cleaned.toStdString();
        bool valid = raw[0] >= 'a' && raw[0] <= 'z';
        for (char letter : raw)
            valid = valid && ((letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '_');
        if (!valid)
            m_errors.insert(QStringLiteral("name"), tr("Start with a lowercase letter and use only a-z, 0-9 and _"));
    }
    Json faceIds = Json::array();
    for (const QVariant &entry : faces) {
        bool ok = false;
        const int faceId = entry.toInt(&ok);
        if (ok && faceId >= 1)
            faceIds.push_back(faceId);
    }
    if (faceIds.empty())
        m_errors.insert(QStringLiteral("cad_faces"), tr("Click at least one face on the 3D model"));
    emit errorsChanged();
    if (!m_errors.isEmpty())
        return;
    m_solver.run("define_surface", {{"name", cleaned.toStdString()}, {"by", "cad_faces"}, {"cad_faces", std::move(faceIds)}},
                 [this](const ToolResult &result) {
                     if (result.m_ok)
                         emit cadSurfaceDefined();
                 });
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

QVariantList CommandsViewModel::definedSurfaces() const
{
    QVariantList list;
    const Json &model = m_solver.model();
    if (model.is_object() && model.contains("surfaces") && model["surfaces"].is_array()) {
        for (const Json &surface : model["surfaces"]) {
            QStringList aliasList;
            if (surface.contains("aliases") && surface["aliases"].is_array()) {
                for (const Json &alias : surface["aliases"])
                    if (alias.is_string())
                        aliasList << q(alias.get<std::string>());
            }
            const QString areaText = surface.contains("area") && surface["area"].is_number()
                ? QString::number(surface["area"].get<double>(), 'g', 4) : QStringLiteral("-");
            list << QVariantMap{
                {"name", q(surface.value("name", std::string()))},
                {"aliases", aliasList.join(QStringLiteral(", "))},
                {"faces", QString::number(surface.value("faces", 0LL))},
                {"area", areaText},
                {"description", q(surface.value("description", std::string()))},
                {"pending", false},
            };
        }
    }
    if (m_solver.pendingSurfaces().is_array()) {
        for (const Json &surface : m_solver.pendingSurfaces()) {
            list << QVariantMap{
                {"name", q(surface.value("name", std::string()))},
                {"aliases", QString()},
                {"faces", QString::number(surface.value("faces", 0LL))},
                {"area", tr("Pending mesh")},
                {"description", q(surface.value("description", std::string()))},
                {"pending", true},
            };
        }
    }
    return list;
}

QString CommandsViewModel::resultsFolder() const { return q(m_solver.resultsFolder()); }

void CommandsViewModel::openResultsFolder() const
{
    const QString folder = resultsFolder();
    if (!folder.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}
