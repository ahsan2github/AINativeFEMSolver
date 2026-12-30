#pragma once
// The menus and their commands: what the application offers, without saying how it looks.
#include <string>
#include <vector>

namespace workbench {

enum class CommandKind {
  Tool,        // runs the solver tool 'target'
  Page,        // shows the settings page 'target'
  Action,      // triggers an application action 'target' (e.g. open the results folder)
  Planned,     // no solver behind it yet
};

struct Command {
  std::string m_label;
  CommandKind m_kind = CommandKind::Tool;
  std::string m_target;
  bool m_picksFile = false;    // its 'path' argument is an existing file
};

struct CommandGroup {
  std::string m_label;         // may be empty
  std::vector<Command> m_commands;
};

struct Menu {
  std::string m_id;
  std::string m_label;
  std::string m_note;          // shown under the tabs, e.g. that a menu has no solver yet
  std::vector<CommandGroup> m_groups;
};

const std::vector<Menu>& menus();

}  // namespace workbench
