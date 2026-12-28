#pragma once
// MCP client over a child process (stdio transport). Speaks revision 2026-07-28 and falls back to the
// 'initialize' handshake for older servers. Not specific to the thermal solver.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "json.h"
#include "ports.h"

namespace workbench {

struct ToolDefinition {
  std::string m_name;
  std::string m_description;
  Json m_inputSchema;
  bool m_readOnly = false;
};

struct ToolResult {
  bool m_ok = false;
  Json m_data;               // structuredContent when ok
  std::string m_text;        // what the server wrote; the error message when !ok
};

class McpClient {
public:
  using ToolCallback = std::function<void(const ToolResult&)>;

  explicit McpClient(IPlatform& platform);
  ~McpClient();

  std::function<void()> m_onReady;                             // connected, tools() is filled
  std::function<void(const std::string& reason)> m_onFailed;   // could not connect, or the server died
  std::function<void(const std::string&)> m_onServerLog;

  void start(const ProcessSpec& server);
  void stop();
  bool ready() const { return m_ready; }
  const std::vector<ToolDefinition>& tools() const { return m_tools; }
  const std::string& instructions() const { return m_instructions; }

  // The callback runs exactly once, also if the server dies first.
  void callTool(const std::string& name, const Json& arguments, ToolCallback done);

private:
  using ReplyHandler = std::function<void(const Json& message)>;
  void request(const std::string& method, Json params, ReplyHandler onReply);
  void notify(const std::string& method);
  void receive(const std::string& line);
  void initializeLegacy();
  void listTools(const std::string& cursor);
  void fail(const std::string& reason);

  IPlatform& m_platform;
  std::unique_ptr<IProcess> m_process;
  std::shared_ptr<int> m_alive;             // expires with each connection, so late timers do nothing
  std::map<int, ReplyHandler> m_pending;
  int m_nextId = 1;
  bool m_ready = false;
  bool m_legacy = false;
  std::vector<ToolDefinition> m_tools;
  std::string m_instructions;
  std::string m_lastLog;
};

}  // namespace workbench
