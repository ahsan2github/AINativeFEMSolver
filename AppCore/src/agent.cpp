#include "workbench/agent.h"

#include <utility>

namespace workbench {
namespace {

constexpr const char* kInstructions = R"(You are a simulation engineer working inside a desktop application. You solve the user's problem ONLY by calling the FEM3D tools; never estimate a result yourself.
Rules:
- Convert every quantity to SI before calling a tool (3 mm = 0.003 m, 20 degC = 293.15 K, 2 kW = 2000 W).
- Call the tools in the typical order. After the geometry changes, call describe_model to learn the exact surface names; use only those names.
- Directions: left = xmin, right = xmax (x axis); front = ymin, back = ymax (y axis); bottom = zmin, top = zmax (z axis). Use the name the user said.
- Before solving, compare the surfaces you used with the user's words. Correct a wrong condition with remove_condition.
- Read every reply. If a call failed, read the error message, fix the arguments and call again. If a result has warnings, check your input.
- Material properties: use assign_material for a named library material, or set_material with the values the user gave. Never make up property values; if you have neither, ask.
- If a property changes by a fixed percentage per K, use set_material with the temperature coefficients (0.12 % per K = 0.0012); do not work out a table. Use set_material_table only when the user lists values at several temperatures.
- If a solve warns about a material table, correct the material and solve again before you answer.
- If something else is missing (a coefficient, an ambient temperature), choose a reasonable value and say so.
- The user can also change the same model with the application's buttons. Such actions are listed at the start of their next message.
- Only thermal analysis is available. If asked for structural analysis or distortion compensation, say that this version has no solver for it.
- For the highest or lowest value over a whole transient run, use query_temperature with over_time = true and take the extreme of the history. A query with a time gives that moment only.
- Never say that something was done (an export, a solve) unless a tool call for it succeeded in this conversation.
- Before the final answer, go through the user's request item by item. If an item still needs a tool call, make the call first.
- When the tools have given everything the user asked for, answer in short plain text without Markdown: results with units (temperatures in K and degC), the boundary conditions, and any assumptions. Report only numbers that a tool returned.)";

Json forModel(const SolverService& solver) {
  Json out = Json::array();
  const std::string guide = solver.surfaceGuide();
  for (const ToolDefinition& tool : solver.tools()) {
    Json parameters = tool.m_inputSchema;
    if (!guide.empty() && parameters.contains("properties") && parameters["properties"].contains("surface"))
      parameters["properties"]["surface"]["description"] = "Surface name. Available: " + guide;
    parameters.erase("oneOf");            // grammar converters handle it badly; the server checks it anyway
    out.push_back({{"type", "function"},
                   {"function", {{"name", tool.m_name}, {"description", tool.m_description}, {"parameters", std::move(parameters)}}}});
  }
  return out;
}

}  // namespace

void Agent::send(const ChatEndpoint& endpoint, const std::string& userText) {
  if (running()) return;
  m_endpoint = endpoint;
  m_run = std::make_shared<int>(0);
  m_turn = 0;
  m_nudged = false;
  if (m_messages.empty())
    m_messages.push_back({{"role", "system"}, {"content", m_solver.instructions() + "\n\n" + kInstructions}});
  m_messages.push_back({{"role", "user"}, {"content", actionsInGui() + userText}});
  nextTurn();
}

std::string Agent::actionsInGui() {
  std::string text;
  const auto& all = m_solver.activities();
  for (; m_seenActivities < all.size(); ++m_seenActivities) {
    const Activity& activity = all[m_seenActivities];
    if (activity.m_origin == Origin::User && activity.m_result.m_ok) text += "- " + activity.m_tool + " " + activity.m_arguments.dump() + "\n";
  }
  return text.empty() ? text : "[Done with the application's buttons since your last message:\n" + text + "]\n\n";
}

void Agent::nextTurn() {
  if (++m_turn > kMaxTurns) return finish("Stopped after " + std::to_string(kMaxTurns) + " steps without an answer.");
  m_calls.clear();
  m_answered = 0;
  m_partialText.clear();
  ChatClient::Handlers handlers;
  handlers.m_onText = [this](const std::string& piece) {
    m_partialText += piece;
    if (m_onText) m_onText(piece);
  };
  handlers.m_onThinking = m_onThinking;
  handlers.m_onDone = [this](const AssistantReply& reply, const std::string& error) { handleReply(reply, error); };
  m_chat.send(m_endpoint, m_messages, forModel(m_solver), std::move(handlers));
}

void Agent::handleReply(const AssistantReply& reply, const std::string& error) {
  if (!error.empty()) return finish(error);
  m_partialText.clear();
  if (reply.m_toolCalls.empty()) {
    if (reply.m_text.find_first_not_of(" \t\r\n") != std::string::npos) {
      m_messages.push_back({{"role", "assistant"}, {"content", reply.m_text}});
      return finish(reply.m_finishReason == "length" ? "The answer was cut off: it reached the length limit." : "");
    }
    if (m_nudged) return finish("The model gave no answer.");
    m_nudged = true;                      // some reasoning models put the whole answer in their thinking
    m_messages.push_back({{"role", "user"}, {"content", "Write your final answer now as plain text in the reply itself."}});
    return nextTurn();
  }
  m_calls = reply.m_toolCalls;
  Json calls = Json::array();
  for (std::size_t i = 0; i < m_calls.size(); ++i) {
    ToolCall& call = m_calls[i];
    if (call.m_id.empty()) call.m_id = "call_" + std::to_string(m_turn) + "_" + std::to_string(i);
    // Chat templates parse the arguments again, so broken JSON in the history would break every later turn.
    const bool valid = Json::parse(call.m_arguments, nullptr, false).is_object();
    calls.push_back({{"id", call.m_id}, {"type", "function"},
                     {"function", {{"name", call.m_name}, {"arguments", valid ? call.m_arguments : std::string("{}")}}}});
  }
  m_messages.push_back({{"role", "assistant"}, {"content", reply.m_text}, {"tool_calls", std::move(calls)}});
  runTool(0);
}

void Agent::runTool(std::size_t index) {
  if (index == m_calls.size()) return nextTurn();
  const ToolCall& call = m_calls[index];
  if (m_onToolStarted) m_onToolStarted(call.m_name, call.m_arguments);
  const auto done = [this, index, name = call.m_name, run = std::weak_ptr<int>(m_run)](const ToolResult& result) {
    if (run.expired()) return;            // stopped meanwhile
    addToolReply(index, result.m_ok ? Json{{"ok", true}, {"result", result.m_data}}.dump() : Json{{"ok", false}, {"error", result.m_text}}.dump());
    if (m_onToolFinished) m_onToolFinished(name, result);
    if (!run.expired()) runTool(index + 1);
  };
  Json arguments = call.m_arguments.empty() ? Json::object() : Json::parse(call.m_arguments, nullptr, false);
  if (!arguments.is_object()) return done({false, nullptr, "the arguments are not a valid JSON object"});
  m_solver.run(call.m_name, std::move(arguments), Origin::Assistant, done);
}

void Agent::addToolReply(std::size_t index, const std::string& content) {
  m_messages.push_back({{"role", "tool"}, {"tool_call_id", m_calls[index].m_id}, {"content", content}});
  m_answered = index + 1;
}

void Agent::stop() {
  if (!running()) return;
  m_chat.abort();
  // Leave a history the model can continue from: every tool call needs a reply.
  for (std::size_t i = m_answered; i < m_calls.size(); ++i) addToolReply(i, R"({"ok": false, "error": "stopped by the user"})");
  if (!m_partialText.empty()) m_messages.push_back({{"role", "assistant"}, {"content", m_partialText}});
  finish({});
}

void Agent::clear() {
  stop();
  m_messages = Json::array();
}

void Agent::finish(const std::string& error) {
  m_run.reset();
  m_calls.clear();
  m_answered = 0;
  m_partialText.clear();
  if (m_onFinished) m_onFinished(error);
}

}  // namespace workbench
