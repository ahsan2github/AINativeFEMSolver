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

std::string trimmed(const std::string& s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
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
  for (char& c : text)
    if (c == ',' || c == ';' || c == '[' || c == ']') c = ' ';
  std::vector<double> values;
  std::size_t pos = 0;
  while ((pos = text.find_first_not_of(" \t\r\n", pos)) != std::string::npos) {
    const std::size_t end = std::min(text.find_first_of(" \t\r\n", pos), text.size());
    const auto v = parse<double>(text.substr(pos, end - pos));
    if (!v) return std::nullopt;
    values.push_back(*v);
    pos = end;
  }
  return values;
}

std::string scalarText(const Json& v) {
  if (v.is_string()) return v.get<std::string>();
  if (v.is_boolean()) return v.get<bool>() ? "yes" : "no";
  if (v.is_null()) return "-";
  if (v.is_number_float()) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.6g", v.get<double>());
    return buffer;
  }
  return v.dump();
}

std::string inlineText(const Json& v) {
  if (!v.is_structured()) return scalarText(v);
  std::string out;
  if (v.is_array()) {
    for (const Json& item : v) out += (out.empty() ? "" : ", ") + (item.is_structured() ? "(" + inlineText(item) + ")" : scalarText(item));
    return out.empty() ? "none" : out;
  }
  for (const auto& [key, value] : v.items()) out += (out.empty() ? "" : ",  ") + readableName(key) + ": " + inlineText(value);
  return out;
}

}  // namespace

std::string readableName(const std::string& identifier) {
  std::string s = identifier;
  for (char& c : s)
    if (c == '_') c = ' ';
  if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

std::vector<FormField> formFields(const ToolDefinition& tool) {
  std::vector<FormField> fields;
  const Json required = tool.inputSchema.value("required", Json::array());
  const Json properties = tool.inputSchema.value("properties", Json::object());
  for (const auto& [name, p] : properties.items()) {
    FormField f;
    f.name = name;
    f.label = readableName(name);
    f.description = p.value("description", std::string());
    for (const Json& r : required) f.required = f.required || r == name;
    const std::string type = p.value("type", std::string("string"));
    if (type == "number") f.kind = FieldKind::Number;
    else if (type == "integer") f.kind = FieldKind::Integer;
    else if (type == "boolean") f.kind = FieldKind::Boolean;
    else if (type == "array") {
      f.kind = FieldKind::NumberList;
      if (p.contains("minItems") && p.contains("maxItems") && p["minItems"] == p["maxItems"]) f.count = p["minItems"].get<int>();
    }
    if (p.contains("enum")) {
      f.kind = FieldKind::Choice;
      for (const Json& e : p["enum"]) f.choices.push_back(scalarText(e));
    }
    if (p.contains("default")) {
      const Json& d = p["default"];
      f.defaultText = d.is_boolean() ? (d.get<bool>() ? "true" : "false") : d.is_array() ? inlineText(d) : scalarText(d);
    }
    fields.push_back(std::move(f));
  }
  return fields;
}

FormResult readForm(const std::vector<FormField>& fields, const std::map<std::string, std::string>& text) {
  FormResult r;
  for (const FormField& f : fields) {
    const auto it = text.find(f.name);
    const std::string t = it == text.end() ? std::string() : trimmed(it->second);
    if (t.empty()) {
      if (f.required) r.errors[f.name] = "Required";
      continue;                           // optional and empty: the solver uses its default
    }
    switch (f.kind) {
      case FieldKind::Text:
      case FieldKind::Choice:
        r.arguments[f.name] = t;
        break;
      case FieldKind::Boolean:
        r.arguments[f.name] = t == "true";
        break;
      case FieldKind::Number:
        if (const auto v = parse<double>(t)) r.arguments[f.name] = *v;
        else r.errors[f.name] = "Enter a number, for example 0.005";
        break;
      case FieldKind::Integer:
        if (const auto v = parse<long long>(t)) r.arguments[f.name] = *v;
        else r.errors[f.name] = "Enter a whole number";
        break;
      case FieldKind::NumberList: {
        const auto v = parseList(t);
        if (!v || v->empty()) r.errors[f.name] = "Enter numbers separated by commas";
        else if (f.count && static_cast<int>(v->size()) != f.count)
          r.errors[f.name] = "Enter " + std::to_string(f.count) + " numbers separated by commas";
        else r.arguments[f.name] = *v;
        break;
      }
    }
  }
  return r;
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
