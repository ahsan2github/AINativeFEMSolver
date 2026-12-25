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
  std::string name;
  std::string description;
  Json inputSchema;
  bool readOnly = false;
};

struct ToolResult {
  bool ok = false;
  Json data;                 // structuredContent when ok
  std::string text;          // what the server wrote; the error message when !ok
};

class McpClient {
public:
  using ToolCallback = std::function<void(const ToolResult&)>;

  explicit McpClient(IPlatform& platform);
  ~McpClient();

  std::function<void()> onReady;                               // connected, tools() is filled
  std::function<void(const std::string& reason)> onFailed;     // could not connect, or the server died
  std::function<void(const std::string&)> onServerLog;

  void start(const ProcessSpec& server);
  void stop();
  bool ready() const { return ready_; }
  const std::vector<ToolDefinition>& tools() const { return tools_; }
  const std::string& instructions() const { return instructions_; }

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

  IPlatform& platform_;
  std::unique_ptr<IProcess> process_;
  std::shared_ptr<int> alive_;              // expires with each connection, so late timers do nothing
  std::map<int, ReplyHandler> pending_;
  int nextId_ = 1;
  bool ready_ = false;
  bool legacy_ = false;
  std::vector<ToolDefinition> tools_;
  std::string instructions_;
  std::string lastLog_;
};

}  // namespace workbench
