#pragma once
// Turns a tool's JSON schema into form fields, and the typed text back into JSON arguments. Because forms come from
// the schema, a new solver tool needs one line in commands.cpp and no GUI code.
#include <map>
#include <string>
#include <vector>

#include "json.h"
#include "mcp_client.h"

namespace workbench {

enum class FieldKind { Text, Number, Integer, Boolean, Choice, NumberList };

struct FormField {
  std::string name;
  std::string label;
  std::string description;
  FieldKind kind = FieldKind::Text;
  bool required = false;
  std::string defaultText;
  std::vector<std::string> choices;
  int count = 0;               // NumberList: exact number of values; 0: any
};

struct FormResult {
  Json arguments = Json::object();
  std::map<std::string, std::string> errors;      // field name -> what is wrong
  bool ok() const { return errors.empty(); }
};

std::vector<FormField> formFields(const ToolDefinition& tool);
FormResult readForm(const std::vector<FormField>& fields, const std::map<std::string, std::string>& text);

std::string readableName(const std::string& identifier);        // "voxel_size" -> "Voxel size"

struct ResultRow {
  std::string label;
  std::string value;
};
std::vector<ResultRow> resultRows(const Json& result);

}  // namespace workbench
