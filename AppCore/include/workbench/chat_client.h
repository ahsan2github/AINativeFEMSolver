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
  std::string id;
  std::string name;
  std::string arguments;       // JSON text, as the model wrote it
};

struct AssistantReply {
  std::string text;
  std::string thinking;
  std::vector<ToolCall> toolCalls;
  std::string finishReason;
};

struct ChatEndpoint {
  std::string baseUrl;         // http://127.0.0.1:1234
  std::string apiKey;
  bool thinking = true;        // let a reasoning model think
  double temperature = 0.2;
  int maxTokens = 4096;
};

// Splits a byte stream into the payloads of its "data:" events. Bytes may arrive cut anywhere.
class SseParser {
public:
  std::vector<std::string> feed(const std::string& bytes);
private:
  std::string buffer_;
};

class ChatClient {
public:
  struct Handlers {
    std::function<void(const std::string&)> onText;
    std::function<void(const std::string&)> onThinking;
    std::function<void(const AssistantReply&, const std::string& error)> onDone;   // error empty: success
  };

  explicit ChatClient(IPlatform& platform) : platform_(platform) {}
  void send(const ChatEndpoint& endpoint, const Json& messages, const Json& tools, Handlers handlers);
  void abort();

private:
  struct Stream;
  IPlatform& platform_;
  std::unique_ptr<IHttpCall> call_;
};

}  // namespace workbench
