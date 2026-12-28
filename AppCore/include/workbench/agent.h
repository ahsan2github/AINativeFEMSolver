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

  Agent(IPlatform& platform, SolverService& solver) : m_chat(platform), m_solver(solver) {}

  std::function<void(const std::string&)> m_onText;                                // piece of the answer
  std::function<void(const std::string&)> m_onThinking;                            // piece of the reasoning
  std::function<void(const std::string& tool, const std::string& arguments)> m_onToolStarted;
  std::function<void(const std::string& tool, const ToolResult&)> m_onToolFinished;
  std::function<void(const std::string& error)> m_onFinished;                      // error empty: answered or stopped

  void send(const ChatEndpoint& endpoint, const std::string& userText);
  void stop();                   // a tool that is already running finishes in the background
  void clear();                  // forget the conversation, keep the model
  bool running() const { return m_run != nullptr; }
  const Json& messages() const { return m_messages; }

private:
  void nextTurn();
  void handleReply(const AssistantReply& reply, const std::string& error);
  void runTool(std::size_t index);
  void addToolReply(std::size_t index, const std::string& content);
  void finish(const std::string& error);
  std::string actionsInGui();

  ChatClient m_chat;
  SolverService& m_solver;
  ChatEndpoint m_endpoint;
  Json m_messages = Json::array();
  std::vector<ToolCall> m_calls;         // of the current reply
  std::size_t m_answered = 0;            // how many of m_calls have a reply in m_messages
  std::string m_partialText;
  std::size_t m_seenActivities = 0;
  std::shared_ptr<int> m_run;            // identity of the current run; late callbacks compare against it
  int m_turn = 0;
  bool m_nudged = false;
};

}  // namespace workbench
