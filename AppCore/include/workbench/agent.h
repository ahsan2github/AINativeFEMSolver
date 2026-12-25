#pragma once
// The chat loop: user text -> model -> tool calls -> solver -> model ... until the model answers in text.
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "chat_client.h"
#include "solver_service.h"

namespace workbench {

class Agent {
public:
  static constexpr int kMaxTurns = 40;

  Agent(IPlatform& platform, SolverService& solver) : chat_(platform), solver_(solver) {}

  std::function<void(const std::string&)> onText;                                  // piece of the answer
  std::function<void(const std::string&)> onThinking;                              // piece of the reasoning
  std::function<void(const std::string& tool, const std::string& arguments)> onToolStarted;
  std::function<void(const std::string& tool, const ToolResult&)> onToolFinished;
  std::function<void(const std::string& error)> onFinished;                        // error empty: answered or stopped

  void send(const ChatEndpoint& endpoint, const std::string& userText);
  void stop();                   // a tool that is already running finishes in the background
  void clear();                  // forget the conversation, keep the model
  bool running() const { return run_ != nullptr; }
  const Json& messages() const { return messages_; }

private:
  void nextTurn();
  void handleReply(const AssistantReply& reply, const std::string& error);
  void runTool(std::size_t index);
  void addToolReply(std::size_t index, const std::string& content);
  void finish(const std::string& error);
  std::string actionsInGui();

  ChatClient chat_;
  SolverService& solver_;
  ChatEndpoint endpoint_;
  Json messages_ = Json::array();
  std::vector<ToolCall> calls_;          // of the current reply
  std::size_t answered_ = 0;             // how many of calls_ have a reply in messages_
  std::string partialText_;
  std::size_t seenActivities_ = 0;
  std::shared_ptr<int> run_;             // identity of the current run; late callbacks compare against it
  int turn_ = 0;
  bool nudged_ = false;
};

}  // namespace workbench
