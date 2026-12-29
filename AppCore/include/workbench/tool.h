#pragma once
// A solver tool, and the answer of one call.
#include <string>

#include "json.h"

namespace workbench {

struct ToolDefinition {
  std::string m_name;          // empty: there is no such tool
  std::string m_description;
  Json m_inputSchema;          // lists the surfaces, solids and materials that exist now
  bool m_readOnly = false;
};

struct ToolResult {
  bool m_ok = false;
  Json m_data;                 // when ok
  std::string m_text;          // the error message when !ok
};

}  // namespace workbench
