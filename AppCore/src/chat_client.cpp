#include "workbench/chat_client.h"

#include <utility>

namespace workbench {

std::vector<std::string> SseParser::feed(const std::string& bytes) {
  buffer_ += bytes;
  std::vector<std::string> events;
  std::size_t end;
  while ((end = buffer_.find('\n')) != std::string::npos) {
    std::string line = buffer_.substr(0, end);
    buffer_.erase(0, end + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("data:", 0) != 0) continue;
    line.erase(0, line.size() > 5 && line[5] == ' ' ? 6 : 5);
    events.push_back(std::move(line));
  }
  return events;
}

struct ChatClient::Stream {
  Handlers handlers;
  SseParser sse;
  AssistantReply reply;
  std::string raw;             // start of the body: holds the message when the server answers with an error
  std::string error;

  static std::string text(const Json& delta, const char* key) {
    const auto it = delta.find(key);
    return it != delta.end() && it->is_string() ? it->get<std::string>() : std::string();
  }

  void receive(const std::string& bytes) {
    if (raw.size() < 8192) raw += bytes;
    for (const std::string& event : sse.feed(bytes)) {
      if (event == "[DONE]") continue;
      const Json message = Json::parse(event, nullptr, false);
      if (!message.is_object()) continue;
      if (message.contains("error")) {
        error = message["error"].is_object() ? message["error"].value("message", std::string("unknown error")) : message["error"].dump();
        continue;
      }
      const Json choices = message.value("choices", Json::array());
      if (choices.empty()) continue;
      const Json& choice = choices[0];
      if (const std::string reason = text(choice, "finish_reason"); !reason.empty()) reply.finishReason = reason;
      if (choice.contains("delta") && choice["delta"].is_object()) add(choice["delta"]);
    }
  }

  void add(const Json& delta) {
    if (const std::string piece = text(delta, "reasoning_content"); !piece.empty()) {
      reply.thinking += piece;
      if (handlers.onThinking) handlers.onThinking(piece);
    }
    if (const std::string piece = text(delta, "content"); !piece.empty()) {
      reply.text += piece;
      if (handlers.onText) handlers.onText(piece);
    }
    if (!delta.contains("tool_calls") || !delta["tool_calls"].is_array()) return;
    for (const Json& part : delta["tool_calls"]) {
      const std::size_t index = part.value("index", 0);
      if (index > 63) continue;
      if (index >= reply.toolCalls.size()) reply.toolCalls.resize(index + 1);
      ToolCall& call = reply.toolCalls[index];
      if (const std::string id = text(part, "id"); !id.empty()) call.id = id;
      if (!part.contains("function")) continue;
      call.name += text(part["function"], "name");
      call.arguments += text(part["function"], "arguments");
    }
  }

  void finish(int status, std::string transportError) {
    if (status != 200) {
      const Json body = Json::parse(raw, nullptr, false);
      if (body.is_object() && body.contains("error") && body["error"].is_object())
        error = body["error"].value("message", std::string());
      if (error.empty()) error = transportError.empty() ? "HTTP status " + std::to_string(status) : transportError;
    } else if (error.empty() && reply.finishReason.empty()) {
      error = transportError.empty() ? "the model's reply was cut off" : transportError;
    }
    handlers.onDone(reply, error);
  }
};

void ChatClient::send(const ChatEndpoint& endpoint, const Json& messages, const Json& tools, Handlers handlers) {
  abort();
  Json body = {{"messages", messages}, {"stream", true}, {"temperature", endpoint.temperature},
               {"max_tokens", endpoint.maxTokens}, {"cache_prompt", true}};
  if (!tools.empty()) {
    body["tools"] = tools;
    body["tool_choice"] = "auto";
  }
  if (!endpoint.thinking) body["chat_template_kwargs"] = {{"enable_thinking", false}};

  HttpRequest request;
  request.method = "POST";
  request.url = endpoint.baseUrl + "/v1/chat/completions";
  request.headers = {{"Content-Type", "application/json"}, {"Accept", "text/event-stream"}};
  if (!endpoint.apiKey.empty()) request.headers["Authorization"] = "Bearer " + endpoint.apiKey;
  request.body = body.dump(-1, ' ', false, Json::error_handler_t::replace);

  auto stream = std::make_shared<Stream>();
  stream->handlers = std::move(handlers);
  call_ = platform_.send(request, {[stream](const std::string& bytes) { stream->receive(bytes); },
                                   [stream](int status, const std::string& error) { stream->finish(status, error); }});
}

void ChatClient::abort() { call_.reset(); }

}  // namespace workbench
