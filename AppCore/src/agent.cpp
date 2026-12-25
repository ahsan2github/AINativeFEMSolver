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
    Json parameters = tool.inputSchema;
    if (!guide.empty() && parameters.contains("properties") && parameters["properties"].contains("surface"))
      parameters["properties"]["surface"]["description"] = "Surface name. Available: " + guide;
    parameters.erase("oneOf");            // grammar converters handle it badly; the server checks it anyway
    out.push_back({{"type", "function"},
                   {"function", {{"name", tool.name}, {"description", tool.description}, {"parameters", std::move(parameters)}}}});
  }
  return out;
}

}  // namespace

void Agent::send(const ChatEndpoint& endpoint, const std::string& userText) {
  if (running()) return;
  endpoint_ = endpoint;
  run_ = std::make_shared<int>(0);
  turn_ = 0;
  nudged_ = false;
  if (messages_.empty())
    messages_.push_back({{"role", "system"}, {"content", solver_.instructions() + "\n\n" + kInstructions}});
  messages_.push_back({{"role", "user"}, {"content", actionsInGui() + userText}});
  nextTurn();
}

std::string Agent::actionsInGui() {
  std::string text;
  const auto& all = solver_.activities();
  for (; seenActivities_ < all.size(); ++seenActivities_) {
    const Activity& activity = all[seenActivities_];
    if (activity.origin == Origin::User && activity.result.ok) text += "- " + activity.tool + " " + activity.arguments.dump() + "\n";
  }
  return text.empty() ? text : "[Done with the application's buttons since your last message:\n" + text + "]\n\n";
}

void Agent::nextTurn() {
  if (++turn_ > kMaxTurns) return finish("Stopped after " + std::to_string(kMaxTurns) + " steps without an answer.");
  calls_.clear();
  answered_ = 0;
  partialText_.clear();
  ChatClient::Handlers handlers;
  handlers.onText = [this](const std::string& piece) {
    partialText_ += piece;
    if (onText) onText(piece);
  };
  handlers.onThinking = onThinking;
  handlers.onDone = [this](const AssistantReply& reply, const std::string& error) { handleReply(reply, error); };
  chat_.send(endpoint_, messages_, forModel(solver_), std::move(handlers));
}

void Agent::handleReply(const AssistantReply& reply, const std::string& error) {
  if (!error.empty()) return finish(error);
  partialText_.clear();
  if (reply.toolCalls.empty()) {
    if (reply.text.find_first_not_of(" \t\r\n") != std::string::npos) {
      messages_.push_back({{"role", "assistant"}, {"content", reply.text}});
      return finish(reply.finishReason == "length" ? "The answer was cut off: it reached the length limit." : "");
    }
    if (nudged_) return finish("The model gave no answer.");
    nudged_ = true;                       // some reasoning models put the whole answer in their thinking
    messages_.push_back({{"role", "user"}, {"content", "Write your final answer now as plain text in the reply itself."}});
    return nextTurn();
  }
  calls_ = reply.toolCalls;
  Json calls = Json::array();
  for (std::size_t i = 0; i < calls_.size(); ++i) {
    ToolCall& call = calls_[i];
    if (call.id.empty()) call.id = "call_" + std::to_string(turn_) + "_" + std::to_string(i);
    // Chat templates parse the arguments again, so broken JSON in the history would break every later turn.
    const bool valid = Json::parse(call.arguments, nullptr, false).is_object();
    calls.push_back({{"id", call.id}, {"type", "function"},
                     {"function", {{"name", call.name}, {"arguments", valid ? call.arguments : std::string("{}")}}}});
  }
  messages_.push_back({{"role", "assistant"}, {"content", reply.text}, {"tool_calls", std::move(calls)}});
  runTool(0);
}

void Agent::runTool(std::size_t index) {
  if (index == calls_.size()) return nextTurn();
  const ToolCall& call = calls_[index];
  if (onToolStarted) onToolStarted(call.name, call.arguments);
  const auto done = [this, index, name = call.name, run = std::weak_ptr<int>(run_)](const ToolResult& result) {
    if (run.expired()) return;            // stopped meanwhile
    addToolReply(index, result.ok ? Json{{"ok", true}, {"result", result.data}}.dump() : Json{{"ok", false}, {"error", result.text}}.dump());
    if (onToolFinished) onToolFinished(name, result);
    if (!run.expired()) runTool(index + 1);
  };
  Json arguments = call.arguments.empty() ? Json::object() : Json::parse(call.arguments, nullptr, false);
  if (!arguments.is_object()) return done({false, nullptr, "the arguments are not a valid JSON object"});
  solver_.run(call.name, std::move(arguments), Origin::Assistant, done);
}

void Agent::addToolReply(std::size_t index, const std::string& content) {
  messages_.push_back({{"role", "tool"}, {"tool_call_id", calls_[index].id}, {"content", content}});
  answered_ = index + 1;
}

void Agent::stop() {
  if (!running()) return;
  chat_.abort();
  // Leave a history the model can continue from: every tool call needs a reply.
  for (std::size_t i = answered_; i < calls_.size(); ++i) addToolReply(i, R"({"ok": false, "error": "stopped by the user"})");
  if (!partialText_.empty()) messages_.push_back({{"role", "assistant"}, {"content", partialText_}});
  finish({});
}

void Agent::clear() {
  stop();
  messages_ = Json::array();
}

void Agent::finish(const std::string& error) {
  run_.reset();
  calls_.clear();
  answered_ = 0;
  partialText_.clear();
  if (onFinished) onFinished(error);
}

}  // namespace workbench
