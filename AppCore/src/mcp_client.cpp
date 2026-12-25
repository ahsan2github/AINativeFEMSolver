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

McpClient::McpClient(IPlatform& platform) : platform_(platform) {}
McpClient::~McpClient() { stop(); }

void McpClient::start(const ProcessSpec& server) {
  stop();
  alive_ = std::make_shared<int>(0);
  legacy_ = false;
  lastLog_.clear();
  process_ = platform_.createProcess();
  process_->onOutputLine = [this](const std::string& line) { receive(line); };
  process_->onErrorLine = [this](const std::string& line) {
    lastLog_ = line;
    if (onServerLog) onServerLog(line);
  };
  process_->onExit = [this](const std::string& reason) { fail(lastLog_.empty() ? reason : reason + ": " + lastLog_); };
  process_->start(server);

  auto answered = std::make_shared<bool>(false);
  request("server/discover", Json::object(), [this, answered](const Json& reply) {
    if (*answered || !process_) return;
    *answered = true;
    if (reply.contains("result")) {
      instructions_ = reply["result"].value("instructions", std::string());
      listTools({});
    } else if (reply["error"].value("code", 0) == kUnsupportedVersion) {
      fail("the solver server speaks no common MCP version");
    } else {
      initializeLegacy();
    }
  });
  platform_.runLater(kProbeTimeoutMs, [this, answered, alive = std::weak_ptr<int>(alive_)] {
    if (alive.expired() || *answered) return;
    *answered = true;
    initializeLegacy();
  });
}

void McpClient::stop() {
  if (process_) {
    process_->stop();
    // stop() may have been reached from one of the process's own callbacks, so free it later.
    platform_.runLater(0, [old = std::shared_ptr<IProcess>(std::move(process_))] {});
  }
  alive_.reset();
  ready_ = false;
  tools_.clear();
  instructions_.clear();
  auto lost = std::move(pending_);
  pending_.clear();
  for (auto& [id, handler] : lost) handler({{"error", {{"message", "the solver server was stopped"}}}});
}

void McpClient::fail(const std::string& reason) {
  stop();
  if (onFailed) onFailed(reason);
}

void McpClient::initializeLegacy() {
  legacy_ = true;
  request("initialize", {{"protocolVersion", kLegacyVersion}, {"capabilities", Json::object()}, {"clientInfo", clientInfo()}},
          [this](const Json& reply) {
            if (!process_) return;
            if (!reply.contains("result")) return fail("the solver server refused the connection: " + errorText(reply));
            instructions_ = reply["result"].value("instructions", std::string());
            notify("notifications/initialized");
            listTools({});
          });
}

void McpClient::listTools(const std::string& cursor) {
  Json params = Json::object();
  if (!cursor.empty()) params["cursor"] = cursor;
  request("tools/list", params, [this](const Json& reply) {
    if (!reply.contains("result")) {
      if (process_) fail("the solver server did not list its tools: " + errorText(reply));
      return;
    }
    const Json& result = reply["result"];
    for (const Json& tool : result.value("tools", Json::array())) {
      ToolDefinition definition;
      definition.name = tool.value("name", std::string());
      definition.description = tool.value("description", std::string());
      definition.inputSchema = tool.value("inputSchema", Json::object());
      definition.readOnly = tool.value("annotations", Json::object()).value("readOnlyHint", false);
      tools_.push_back(std::move(definition));
    }
    const std::string next = result.value("nextCursor", std::string());
    if (!next.empty()) return listTools(next);
    ready_ = true;
    if (onReady) onReady();
  });
}

void McpClient::callTool(const std::string& name, const Json& arguments, ToolCallback done) {
  if (!process_ || !ready_) {
    done({false, nullptr, "the solver is not connected"});
    return;
  }
  request("tools/call", {{"name", name}, {"arguments", arguments}}, [done = std::move(done)](const Json& reply) {
    ToolResult toolResult;
    if (!reply.contains("result")) {
      toolResult.text = errorText(reply);
      return done(toolResult);
    }
    const Json& result = reply["result"];
    if (result.value("resultType", std::string("complete")) != "complete") {
      toolResult.text = "the solver server asked for input, which this application does not support";
      return done(toolResult);
    }
    for (const Json& part : result.value("content", Json::array()))
      if (part.value("type", std::string()) == "text") toolResult.text += part.value("text", std::string());
    toolResult.ok = !result.value("isError", false);
    if (toolResult.ok) {
      toolResult.data = result.contains("structuredContent") ? result["structuredContent"] : Json::parse(toolResult.text, nullptr, false);
      if (toolResult.data.is_discarded()) toolResult.data = {{"text", toolResult.text}};
    }
    done(toolResult);
  });
}

void McpClient::request(const std::string& method, Json params, ReplyHandler onReply) {
  const int id = nextId_++;
  if (!legacy_)
    params["_meta"] = {{"io.modelcontextprotocol/protocolVersion", kVersion},
                       {"io.modelcontextprotocol/clientInfo", clientInfo()},
                       {"io.modelcontextprotocol/clientCapabilities", Json::object()}};
  pending_[id] = std::move(onReply);
  const Json message = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}};
  process_->writeLine(message.dump(-1, ' ', false, Json::error_handler_t::replace));
}

void McpClient::notify(const std::string& method) {
  process_->writeLine(Json{{"jsonrpc", "2.0"}, {"method", method}}.dump());
}

void McpClient::receive(const std::string& line) {
  const Json message = Json::parse(line, nullptr, false);
  if (!message.is_object() || !message.contains("id") || !message["id"].is_number_integer()) return;   // noise or a notification
  if (!message.contains("result") && !message.contains("error")) return;
  const auto it = pending_.find(message["id"].get<int>());
  if (it == pending_.end()) return;
  const ReplyHandler handler = std::move(it->second);
  pending_.erase(it);
  handler(message);
}

}  // namespace workbench
