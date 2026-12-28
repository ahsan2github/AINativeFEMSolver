#pragma once
// Client for an OpenAI-compatible /v1/chat/completions endpoint, streaming.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "json.h"
#include "ports.h"

namespace workbench {

struct ToolCall {
  std::string m_id;
  std::string m_name;
  std::string m_arguments;     // JSON text, as the model wrote it
};

struct AssistantReply {
  std::string m_text;
  std::string m_thinking;
  std::vector<ToolCall> m_toolCalls;
  std::string m_finishReason;
};

struct ChatEndpoint {
  std::string m_baseUrl;       // http://127.0.0.1:1234
  std::string m_apiKey;
  bool m_thinking = true;      // let a reasoning model think
  double m_temperature = 0.2;
  int m_maxTokens = 4096;
};

// Splits a byte stream into the payloads of its "data:" events. Bytes may arrive cut anywhere.
class SseParser {
public:
  std::vector<std::string> feed(const std::string& bytes);
private:
  std::string m_buffer;
};

class ChatClient {
public:
  struct Handlers {
    std::function<void(const std::string&)> m_onText;
    std::function<void(const std::string&)> m_onThinking;
    std::function<void(const AssistantReply&, const std::string& error)> m_onDone;  // error empty: success
  };

  explicit ChatClient(IPlatform& platform) : m_platform(platform) {}
  void send(const ChatEndpoint& endpoint, const Json& messages, const Json& tools, Handlers handlers);
  void abort();

private:
  struct Stream;
  IPlatform& m_platform;
  std::unique_ptr<IHttpCall> m_call;
};

}  // namespace workbench
