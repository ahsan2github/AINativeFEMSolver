#include "workbench/mcp_client.h"

#include <utility>

namespace workbench {
namespace {

constexpr const char* kVersion = "2026-07-28";
constexpr const char* kLegacyVersion = "2025-11-25";
constexpr int kUnsupportedVersion = -32022;
constexpr int kProbeTimeoutMs = 20000;       // Python plus the solver module can take seconds to load

Json clientInfo() { return {{"name", "fem3d-workbench"}, {"version", "1.0.0"}}; }

std::string errorText(const Json& message) {
  if (!message.contains("error")) return {};
  return message["error"].value("message", std::string("unknown error"));
}

}  // namespace

McpClient::McpClient(IPlatform& platform) : m_platform(platform) {}
McpClient::~McpClient() { stop(); }

void McpClient::start(const ProcessSpec& server) {
  stop();
  m_alive = std::make_shared<int>(0);
  m_legacy = false;
  m_lastLog.clear();
  m_process = m_platform.createProcess();
  m_process->m_onOutputLine = [this](const std::string& line) { receive(line); };
  m_process->m_onErrorLine = [this](const std::string& line) {
    m_lastLog = line;
    if (m_onServerLog) m_onServerLog(line);
  };
  m_process->m_onExit = [this](const std::string& reason) { fail(m_lastLog.empty() ? reason : reason + ": " + m_lastLog); };
  m_process->start(server);

  auto answered = std::make_shared<bool>(false);
  request("server/discover", Json::object(), [this, answered](const Json& reply) {
    if (*answered || !m_process) return;
    *answered = true;
    if (reply.contains("result")) {
      m_instructions = reply["result"].value("instructions", std::string());
      listTools({});
    } else if (reply["error"].value("code", 0) == kUnsupportedVersion) {
      fail("the solver server speaks no common MCP version");
    } else {
      initializeLegacy();
    }
  });
  m_platform.runLater(kProbeTimeoutMs, [this, answered, alive = std::weak_ptr<int>(m_alive)] {
    if (alive.expired() || *answered) return;
    *answered = true;
    initializeLegacy();
  });
}

void McpClient::stop() {
  if (m_process) {
    m_process->stop();
    // stop() may have been reached from one of the process's own callbacks, so free it later.
    m_platform.runLater(0, [old = std::shared_ptr<IProcess>(std::move(m_process))] {});
  }
  m_alive.reset();
  m_ready = false;
  m_tools.clear();
  m_instructions.clear();
  auto lost = std::move(m_pending);
  m_pending.clear();
  for (auto& [id, handler] : lost) handler({{"error", {{"message", "the solver server was stopped"}}}});
}

void McpClient::fail(const std::string& reason) {
  stop();
  if (m_onFailed) m_onFailed(reason);
}

void McpClient::initializeLegacy() {
  m_legacy = true;
  request("initialize", {{"protocolVersion", kLegacyVersion}, {"capabilities", Json::object()}, {"clientInfo", clientInfo()}},
          [this](const Json& reply) {
            if (!m_process) return;
            if (!reply.contains("result")) return fail("the solver server refused the connection: " + errorText(reply));
            m_instructions = reply["result"].value("instructions", std::string());
            notify("notifications/initialized");
            listTools({});
          });
}

void McpClient::listTools(const std::string& cursor) {
  Json params = Json::object();
  if (!cursor.empty()) params["cursor"] = cursor;
  request("tools/list", params, [this](const Json& reply) {
    if (!reply.contains("result")) {
      if (m_process) fail("the solver server did not list its tools: " + errorText(reply));
      return;
    }
    const Json& result = reply["result"];
    for (const Json& tool : result.value("tools", Json::array())) {
      ToolDefinition definition;
      definition.m_name = tool.value("name", std::string());
      definition.m_description = tool.value("description", std::string());
      definition.m_inputSchema = tool.value("inputSchema", Json::object());
      definition.m_readOnly = tool.value("annotations", Json::object()).value("readOnlyHint", false);
      m_tools.push_back(std::move(definition));
    }
    const std::string next = result.value("nextCursor", std::string());
    if (!next.empty()) return listTools(next);
    m_ready = true;
    if (m_onReady) m_onReady();
  });
}

void McpClient::callTool(const std::string& name, const Json& arguments, ToolCallback done) {
  if (!m_process || !m_ready) {
    done({false, nullptr, "the solver is not connected"});
    return;
  }
  request("tools/call", {{"name", name}, {"arguments", arguments}}, [done = std::move(done)](const Json& reply) {
    ToolResult toolResult;
    if (!reply.contains("result")) {
      toolResult.m_text = errorText(reply);
      return done(toolResult);
    }
    const Json& result = reply["result"];
    if (result.value("resultType", std::string("complete")) != "complete") {
      toolResult.m_text = "the solver server asked for input, which this application does not support";
      return done(toolResult);
    }
    for (const Json& part : result.value("content", Json::array()))
      if (part.value("type", std::string()) == "text") toolResult.m_text += part.value("text", std::string());
    toolResult.m_ok = !result.value("isError", false);
    if (toolResult.m_ok) {
      toolResult.m_data = result.contains("structuredContent") ? result["structuredContent"] : Json::parse(toolResult.m_text, nullptr, false);
      if (toolResult.m_data.is_discarded()) toolResult.m_data = {{"text", toolResult.m_text}};
    }
    done(toolResult);
  });
}

void McpClient::request(const std::string& method, Json params, ReplyHandler onReply) {
  const int id = m_nextId++;
  if (!m_legacy)
    params["_meta"] = {{"io.modelcontextprotocol/protocolVersion", kVersion},
                       {"io.modelcontextprotocol/clientInfo", clientInfo()},
                       {"io.modelcontextprotocol/clientCapabilities", Json::object()}};
  m_pending[id] = std::move(onReply);
  const Json message = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}};
  m_process->writeLine(message.dump(-1, ' ', false, Json::error_handler_t::replace));
}

void McpClient::notify(const std::string& method) {
  m_process->writeLine(Json{{"jsonrpc", "2.0"}, {"method", method}}.dump());
}

void McpClient::receive(const std::string& line) {
  const Json message = Json::parse(line, nullptr, false);
  if (!message.is_object() || !message.contains("id") || !message["id"].is_number_integer()) return;   // noise or a notification
  if (!message.contains("result") && !message.contains("error")) return;
  const auto it = m_pending.find(message["id"].get<int>());
  if (it == m_pending.end()) return;
  const ReplyHandler handler = std::move(it->second);
  m_pending.erase(it);
  handler(message);
}

}  // namespace workbench
