#include "workbench/chat_client.h"

#include <utility>

namespace workbench {

std::vector<std::string> SseParser::feed(const std::string& bytes) {
  m_buffer += bytes;
  std::vector<std::string> events;
  std::size_t end;
  while ((end = m_buffer.find('\n')) != std::string::npos) {
    std::string line = m_buffer.substr(0, end);
    m_buffer.erase(0, end + 1);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("data:", 0) != 0) continue;
    line.erase(0, line.size() > 5 && line[5] == ' ' ? 6 : 5);
    events.push_back(std::move(line));
  }
  return events;
}

struct ChatClient::Stream {
  Handlers m_handlers;
  SseParser m_sse;
  AssistantReply m_reply;
  std::string m_raw;           // start of the body: holds the message when the server answers with an error
  std::string m_error;

  static std::string text(const Json& delta, const char* key) {
    const auto it = delta.find(key);
    return it != delta.end() && it->is_string() ? it->get<std::string>() : std::string();
  }

  void receive(const std::string& bytes) {
    if (m_raw.size() < 8192) m_raw += bytes;
    for (const std::string& event : m_sse.feed(bytes)) {
      if (event == "[DONE]") continue;
      const Json message = Json::parse(event, nullptr, false);
      if (!message.is_object()) continue;
      if (message.contains("error")) {
        m_error = message["error"].is_object() ? message["error"].value("message", std::string("unknown error")) : message["error"].dump();
        continue;
      }
      const Json choices = message.value("choices", Json::array());
      if (choices.empty()) continue;
      const Json& choice = choices[0];
      if (const std::string reason = text(choice, "finish_reason"); !reason.empty()) m_reply.m_finishReason = reason;
      if (choice.contains("delta") && choice["delta"].is_object()) add(choice["delta"]);
    }
  }

  void add(const Json& delta) {
    if (const std::string piece = text(delta, "reasoning_content"); !piece.empty()) {
      m_reply.m_thinking += piece;
      if (m_handlers.m_onThinking) m_handlers.m_onThinking(piece);
    }
    if (const std::string piece = text(delta, "content"); !piece.empty()) {
      m_reply.m_text += piece;
      if (m_handlers.m_onText) m_handlers.m_onText(piece);
    }
    if (!delta.contains("tool_calls") || !delta["tool_calls"].is_array()) return;
    for (const Json& part : delta["tool_calls"]) {
      const std::size_t index = part.value("index", 0);
      if (index > 63) continue;
      if (index >= m_reply.m_toolCalls.size()) m_reply.m_toolCalls.resize(index + 1);
      ToolCall& call = m_reply.m_toolCalls[index];
      if (const std::string id = text(part, "id"); !id.empty()) call.m_id = id;
      if (!part.contains("function")) continue;
      call.m_name += text(part["function"], "name");
      call.m_arguments += text(part["function"], "arguments");
    }
  }

  void finish(int status, std::string transportError) {
    if (status != 200) {
      const Json body = Json::parse(m_raw, nullptr, false);
      if (body.is_object() && body.contains("error") && body["error"].is_object())
        m_error = body["error"].value("message", std::string());
      if (m_error.empty()) m_error = transportError.empty() ? "HTTP status " + std::to_string(status) : transportError;
    } else if (m_error.empty() && m_reply.m_finishReason.empty()) {
      m_error = transportError.empty() ? "the model's reply was cut off" : transportError;
    }
    m_handlers.m_onDone(m_reply, m_error);
  }
};

void ChatClient::send(const ChatEndpoint& endpoint, const Json& messages, const Json& tools, Handlers handlers) {
  abort();
  Json body = {{"messages", messages}, {"stream", true}, {"temperature", endpoint.m_temperature},
               {"max_tokens", endpoint.m_maxTokens}, {"cache_prompt", true}};
  if (!tools.empty()) {
    body["tools"] = tools;
    body["tool_choice"] = "auto";
  }
  if (!endpoint.m_thinking) body["chat_template_kwargs"] = {{"enable_thinking", false}};

  HttpRequest request;
  request.m_method = "POST";
  request.m_url = endpoint.m_baseUrl + "/v1/chat/completions";
  request.m_headers = {{"Content-Type", "application/json"}, {"Accept", "text/event-stream"}};
  if (!endpoint.m_apiKey.empty()) request.m_headers["Authorization"] = "Bearer " + endpoint.m_apiKey;
  request.m_body = body.dump(-1, ' ', false, Json::error_handler_t::replace);

  auto stream = std::make_shared<Stream>();
  stream->m_handlers = std::move(handlers);
  m_call = m_platform.send(request, {[stream](const std::string& bytes) { stream->receive(bytes); },
                                     [stream](int status, const std::string& error) { stream->finish(status, error); }});
}

void ChatClient::abort() { m_call.reset(); }

}  // namespace workbench
