#pragma once
// Turns a tool's JSON schema into form fields, and the typed text back into JSON arguments. Because forms come from
// the schema, a new solver tool needs one line in commands.cpp and no GUI code.
#include <map>
#include <string>
#include <vector>

#include "json.h"
#include "tool.h"

namespace workbench {

enum class FieldKind { Text, Number, Integer, Boolean, Choice, NumberList, IntegerList };

struct FormField {
  std::string m_name;
  std::string m_label;
  std::string m_description;
  FieldKind m_kind = FieldKind::Text;
  bool m_required = false;
  std::string m_defaultText;
  std::vector<std::string> m_choices;
  int m_count = 0;             // NumberList: exact number of values; 0: any
};

struct FormResult {
  Json m_arguments = Json::object();
  std::map<std::string, std::string> m_errors;    // field name -> what is wrong
  bool ok() const { return m_errors.empty(); }
};

std::vector<FormField> formFields(const ToolDefinition& tool);
FormResult readForm(const std::vector<FormField>& fields, const std::map<std::string, std::string>& text);

std::string readableName(const std::string& identifier);        // "element_size" -> "Element size"

struct ResultRow {
  std::string m_label;
  std::string m_value;
};
std::vector<ResultRow> resultRows(const Json& result);

}  // namespace workbench
