#pragma once
// The menus and their commands: what the application offers, without saying how it looks.
#include <string>
#include <vector>

namespace workbench {

enum class CommandKind {
  Tool,        // runs the solver tool 'target'
  Page,        // shows the settings page 'target'
  Planned,     // no solver behind it yet
};

struct Command {
  std::string label;
  CommandKind kind = CommandKind::Tool;
  std::string target;
  bool picksFile = false;      // its 'path' argument is an existing file
};

struct CommandGroup {
  std::string label;           // may be empty
  std::vector<Command> commands;
};

struct Menu {
  std::string id;
  std::string label;
  std::string note;            // shown under the tabs, e.g. that a menu has no solver yet
  std::vector<CommandGroup> groups;
};

const std::vector<Menu>& menus();

}  // namespace workbench
