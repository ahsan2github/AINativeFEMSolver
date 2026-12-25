#include "workbench/form.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <optional>
#include <type_traits>

namespace workbench {
namespace {

std::string trimmed(const std::string& text) {
  const auto start = text.find_first_not_of(" \t\r\n");
  return start == std::string::npos ? std::string() : text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1);
}

// Not strtod: that reads "0,5" or "0.5" depending on the computer's language.
template <class T>
std::optional<T> parse(const std::string& text) {
  const char* begin = text.data();
  const char* end = begin + text.size();
  if (begin != end && *begin == '+') ++begin;
  T value{};
  const auto [stop, ec] = std::from_chars(begin, end, value);
  if (ec != std::errc() || stop != end || text.empty()) return std::nullopt;
  if constexpr (std::is_floating_point_v<T>)
    if (!std::isfinite(value)) return std::nullopt;
  return value;
}

std::optional<std::vector<double>> parseList(std::string text) {
  for (char& letter : text)
    if (letter == ',' || letter == ';' || letter == '[' || letter == ']') letter = ' ';
  std::vector<double> values;
  std::size_t pos = 0;
  while ((pos = text.find_first_not_of(" \t\r\n", pos)) != std::string::npos) {
    const std::size_t end = std::min(text.find_first_of(" \t\r\n", pos), text.size());
    const auto value = parse<double>(text.substr(pos, end - pos));
    if (!value) return std::nullopt;
    values.push_back(*value);
    pos = end;
  }
  return values;
}

std::string scalarText(const Json& value) {
  if (value.is_string()) return value.get<std::string>();
  if (value.is_boolean()) return value.get<bool>() ? "yes" : "no";
  if (value.is_null()) return "-";
  if (value.is_number_float()) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.6g", value.get<double>());
    return buffer;
  }
  return value.dump();
}

std::string inlineText(const Json& json) {
  if (!json.is_structured()) return scalarText(json);
  std::string out;
  if (json.is_array()) {
    for (const Json& item : json) out += (out.empty() ? "" : ", ") + (item.is_structured() ? "(" + inlineText(item) + ")" : scalarText(item));
    return out.empty() ? "none" : out;
  }
  for (const auto& [key, value] : json.items()) out += (out.empty() ? "" : ",  ") + readableName(key) + ": " + inlineText(value);
  return out;
}

}  // namespace

std::string readableName(const std::string& identifier) {
  std::string name = identifier;
  for (char& letter : name)
    if (letter == '_') letter = ' ';
  if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
  return name;
}

std::vector<FormField> formFields(const ToolDefinition& tool) {
  std::vector<FormField> fields;
  const Json required = tool.inputSchema.value("required", Json::array());
  const Json properties = tool.inputSchema.value("properties", Json::object());
  for (const auto& [name, property] : properties.items()) {
    FormField field;
    field.name = name;
    field.label = readableName(name);
    field.description = property.value("description", std::string());
    for (const Json& entry : required) field.required = field.required || entry == name;
    const std::string type = property.value("type", std::string("string"));
    if (type == "number") field.kind = FieldKind::Number;
    else if (type == "integer") field.kind = FieldKind::Integer;
    else if (type == "boolean") field.kind = FieldKind::Boolean;
    else if (type == "array") {
      field.kind = FieldKind::NumberList;
      if (property.contains("minItems") && property.contains("maxItems") && property["minItems"] == property["maxItems"]) field.count = property["minItems"].get<int>();
    }
    if (property.contains("enum")) {
      field.kind = FieldKind::Choice;
      for (const Json& choice : property["enum"]) field.choices.push_back(scalarText(choice));
    }
    if (property.contains("default")) {
      const Json& value = property["default"];
      field.defaultText = value.is_boolean() ? (value.get<bool>() ? "true" : "false") : value.is_array() ? inlineText(value) : scalarText(value);
    }
    fields.push_back(std::move(field));
  }
  return fields;
}

FormResult readForm(const std::vector<FormField>& fields, const std::map<std::string, std::string>& text) {
  FormResult result;
  for (const FormField& field : fields) {
    const auto it = text.find(field.name);
    const std::string input = it == text.end() ? std::string() : trimmed(it->second);
    if (input.empty()) {
      if (field.required) result.errors[field.name] = "Required";
      continue;                           // optional and empty: the solver uses its default
    }
    switch (field.kind) {
      case FieldKind::Text:
      case FieldKind::Choice:
        result.arguments[field.name] = input;
        break;
      case FieldKind::Boolean:
        result.arguments[field.name] = input == "true";
        break;
      case FieldKind::Number:
        if (const auto number = parse<double>(input)) result.arguments[field.name] = *number;
        else result.errors[field.name] = "Enter a number, for example 0.005";
        break;
      case FieldKind::Integer:
        if (const auto number = parse<long long>(input)) result.arguments[field.name] = *number;
        else result.errors[field.name] = "Enter a whole number";
        break;
      case FieldKind::NumberList: {
        const auto numbers = parseList(input);
        if (!numbers || numbers->empty()) result.errors[field.name] = "Enter numbers separated by commas";
        else if (field.count && static_cast<int>(numbers->size()) != field.count)
          result.errors[field.name] = "Enter " + std::to_string(field.count) + " numbers separated by commas";
        else result.arguments[field.name] = *numbers;
        break;
      }
    }
  }
  return result;
}

std::vector<ResultRow> resultRows(const Json& result) {
  std::vector<ResultRow> rows;
  if (!result.is_object()) {
    if (!result.is_null()) rows.push_back({"Result", inlineText(result)});
    return rows;
  }
  for (const auto& [key, value] : result.items()) {
    const bool table = value.is_array() && !value.empty() && value[0].is_object();
    if (!table) {
      rows.push_back({readableName(key), inlineText(value)});
      continue;
    }
    for (const Json& item : value) {      // one row per entry, labelled with its name
      Json rest = item;
      const std::string name = item.value("name", std::string());
      rest.erase("name");
      rows.push_back({name.empty() ? readableName(key) : name, inlineText(rest)});
    }
  }
  return rows;
}

}  // namespace workbench
