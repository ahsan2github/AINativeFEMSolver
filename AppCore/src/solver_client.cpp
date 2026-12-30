#include "workbench/solver_client.h"

#include <filesystem>
#include <fstream>
#include <utility>

namespace workbench {
namespace {

constexpr const char* kServerScript = "ThermalSolver/python/server.py";

std::string text(const Json& message, const char* key) {
  const auto it = message.find(key);
  return it != message.end() && it->is_string() ? it->get<std::string>() : std::string();
}

ToolResult resultOf(const Json& message) {
  ToolResult result;
  result.m_ok = message.value("ok", false);
  if (result.m_ok) result.m_data = message.value("result", Json::object());
  else result.m_text = text(message, "error");
  return result;
}

template <class Function, class... Arguments>
void notify(const Function& function, const Arguments&... arguments) {
  if (function) function(arguments...);
}

}  // namespace

// ---- the process ----

void SolverClient::start(const ProcessSpec& server) {
  m_server = server;
  m_restartReason.clear();
  m_modelCalls = Json::array();
  close();
  auto calls = std::move(m_calls);
  m_calls.clear();
  for (auto& [id, call] : calls) finish({Origin::User, call.m_tool, call.m_arguments, {false, nullptr, "the solver was restarted"}}, call.m_done);
  if (m_chatRunning) finishChat("The solver was restarted.");
  busyChanged();
  m_model = nullptr;
  m_pendingSurfaces = Json::array();
  m_resultsFolder.clear();
  m_modelMessage.clear();
  setGeometry({}, {}, {});
  launch("Starting the solver...");
  notify(m_callbacks.m_onModelChanged);
}

void SolverClient::launch(std::string message) {
  m_connection = std::make_shared<int>(0);
  m_lastLog.clear();
  m_process = m_platform.createProcess();
  m_process->m_onOutputLine = [this](const std::string& line) { receive(line); };
  m_process->m_onErrorLine = [this](const std::string& line) { m_lastLog = line; };
  m_process->m_onExit = [this](const std::string& reason) { lost(m_lastLog.empty() ? reason : reason + ": " + m_lastLog); };
  setState(State::Connecting, std::move(message));
  m_process->start(m_server);
}

void SolverClient::close() {
  m_connection.reset();
  m_chatTool = false;
  if (!m_process) return;
  m_process->stop();
  // This may have been reached from one of the process's own callbacks, so free it later.
  m_platform.runLater(0, [old = std::shared_ptr<IProcess>(std::move(m_process))] {});
}

void SolverClient::stop() {
  close();
  auto calls = std::move(m_calls);
  m_calls.clear();
  for (auto& [id, call] : calls) finish({Origin::User, call.m_tool, call.m_arguments, {false, nullptr, "the solver was stopped"}}, call.m_done);
  if (m_chatRunning) finishChat({});
  busyChanged();
  setState(State::Stopped, {});
}

void SolverClient::lost(const std::string& error) {
  const bool wasReady = m_state == State::Ready;       // else it cannot start, or crashes while the model is rebuilt
  close();
  auto calls = std::move(m_calls);
  m_calls.clear();
  if (wasReady) {
    m_restartReason = error;
    launch("Restarting the solver...");
  } else {
    setState(State::Failed, error);
  }
  for (auto& [id, call] : calls) finish({Origin::User, call.m_tool, call.m_arguments, {false, nullptr, error}}, call.m_done);
  if (m_chatRunning) finishChat("The solver was restarted: " + error);
  busyChanged();
}

void SolverClient::later(int milliseconds, std::function<void()> task) {
  m_platform.runLater(milliseconds, [connection = std::weak_ptr<int>(m_connection), task = std::move(task)] {
    if (!connection.expired()) task();
  });
}

void SolverClient::send(const Json& message) {
  if (m_process) m_process->writeLine(message.dump(-1, ' ', false, Json::error_handler_t::replace));
}

void SolverClient::receive(const std::string& line) {
  const Json message = Json::parse(line, nullptr, false);
  if (!message.is_object()) return;                    // noise
  const std::string type = text(message, "type");
  if (type == "model") {
    receiveModel(message);
  } else if (type == "ready") {
    if (m_modelCalls.empty() && m_history.empty()) return setState(State::Ready, {});
    send({{"type", "restore"}, {"calls", m_modelCalls}, {"history", m_history}});
  } else if (type == "restored") {
    std::string note;
    if (!m_restartReason.empty()) note = "The solver was restarted and the model rebuilt, without results (" + m_restartReason + ")";
    const Json errors = message.value("errors", Json::array());
    if (!errors.empty()) note = "The model could not be rebuilt completely: " + errors[0].get<std::string>();
    setState(State::Ready, note);
  } else if (type == "geometry") {
    setGeometry(text(message, "path"), text(message, "mesh_path"), text(message, "message"));
  } else if (type == "progress") {
    if (busy()) setProgress(text(message, "text"), message["fraction"].is_number() ? message["fraction"].get<double>() : -1);
  } else if (type == "reply") {
    const auto it = m_calls.find(message.value("id", 0));
    if (it == m_calls.end()) return;
    const Call call = std::move(it->second);
    m_calls.erase(it);
    busyChanged();
    finish({Origin::User, call.m_tool, call.m_arguments, resultOf(message)}, call.m_done);
  } else {
    receiveChat(type, message);
  }
}

void SolverClient::receiveModel(const Json& message) {
  m_model = message.value("model", Json(nullptr));
  m_pendingSurfaces = message.value("pending_surfaces", Json::array());
  m_resultsFolder = text(message, "results_folder");
  m_modelMessage = text(message, "message");
  m_tools.clear();
  for (const Json& tool : message.value("tools", Json::array()))
    m_tools.push_back({text(tool, "name"), text(tool, "description"), tool.value("parameters", Json::object()), tool.value("read_only", false)});
  notify(m_callbacks.m_onModelChanged);
}

// ---- tools ----

void SolverClient::run(const std::string& tool, Json arguments, ToolCallback done) {
  if (m_state != State::Ready)
    return finish({Origin::User, tool, std::move(arguments), {false, nullptr, "the solver is not connected"}}, done);
  if (!m_message.empty()) setState(State::Ready, {});            // the note about a restart has been seen
  const int id = m_nextId++;
  send({{"type", "call"}, {"id", id}, {"name", tool}, {"arguments", arguments}});
  m_calls[id] = {tool, std::move(arguments), std::move(done)};
  busyChanged();
}

void SolverClient::cancel() {
  if (m_calls.empty() || m_state != State::Ready) return;
  for (const auto& [id, call] : m_calls) send({{"type", "cancel"}, {"id", id}});
  setProgress("Cancelling...", -1);
  later(kCancelGraceMs, [this, last = m_calls.rbegin()->first] {
    if (!m_calls.empty() && m_calls.begin()->first <= last) lost("cancelled by the user");
  });
}

void SolverClient::finish(Activity activity, const ToolCallback& done) {
  if (activity.m_result.m_ok && !tool(activity.m_tool).m_readOnly)
    m_modelCalls.push_back({{"name", activity.m_tool}, {"arguments", activity.m_arguments}});
  m_activities.push_back(std::move(activity));
  const Activity copy = m_activities.back();                     // the callbacks may run another tool
  notify(m_callbacks.m_onActivity, copy);
  if (done) done(copy.m_result);
}

ToolDefinition SolverClient::tool(const std::string& name) const {
  for (const ToolDefinition& definition : m_tools)
    if (definition.m_name == name) return definition;
  return {};
}

// ---- chat ----

void SolverClient::sendChat(const ChatEndpoint& endpoint, const std::string& userText) {
  if (m_chatRunning) return;
  m_chatRunning = true;
  ++m_chat;
  if (m_state != State::Ready) return finishChat("The solver is not connected.");
  if (!m_message.empty()) setState(State::Ready, {});
  send({{"type", "chat"}, {"chat", m_chat}, {"text", userText},
        {"endpoint", {{"base_url", endpoint.m_baseUrl}, {"api_key", endpoint.m_apiKey}, {"thinking", endpoint.m_thinking},
                      {"temperature", endpoint.m_temperature}, {"max_tokens", endpoint.m_maxTokens}}}});
}

void SolverClient::stopChat() {
  if (!m_chatRunning) return;
  send({{"type", "stop"}});
  if (m_chatTool) setProgress("Cancelling...", -1);
  later(kCancelGraceMs, [this, tool = m_chatTools] {
    if (m_chatTool && m_chatTools == tool) lost("cancelled by the user");
  });
}

void SolverClient::clearChat() {
  stopChat();
  send({{"type", "clear"}});
  if (m_chatRunning) finishChat({});
  m_history = Json::array();
}

void SolverClient::receiveChat(const std::string& type, const Json& message) {
  const int chat = message.value("chat", 0);
  const bool current = m_chatRunning && chat == m_chat;           // else the user has cleared the conversation meanwhile
  if (type == "message") {
    if (current || chat == 0) m_history.push_back(message["message"]);      // 0: while a conversation is restored
  } else if (type == "text") {
    if (current) notify(m_callbacks.m_onText, text(message, "text"));
  } else if (type == "thinking") {
    if (current) notify(m_callbacks.m_onThinking, text(message, "text"));
  } else if (type == "tool_started") {
    m_chatTool = true;
    ++m_chatTools;
    busyChanged();
    if (current) notify(m_callbacks.m_onToolStarted, text(message, "name"), text(message, "arguments"));
  } else if (type == "tool_finished") {
    m_chatTool = false;
    busyChanged();
    const ToolResult result = resultOf(message);
    if (current) notify(m_callbacks.m_onToolFinished, text(message, "name"), result);
    finish({Origin::Assistant, text(message, "name"), message.value("arguments", Json::object()), result}, {});
  } else if (type == "chat_finished") {
    if (current) finishChat(text(message, "error"));
  }
}

void SolverClient::finishChat(const std::string& error) {
  m_chatRunning = false;
  notify(m_callbacks.m_onChatFinished, error);
}

// ---- what is shown ----

void SolverClient::setState(State state, std::string message) {
  m_state = state;
  m_message = std::move(message);
  notify(m_callbacks.m_onStateChanged);
}

void SolverClient::setGeometry(std::string file, std::string meshFile, std::string message) {
  if (file == m_geometryFile && meshFile == m_meshFile && message == m_geometryMessage) return;
  m_geometryFile = std::move(file);
  m_meshFile = std::move(meshFile);
  m_geometryMessage = std::move(message);
  notify(m_callbacks.m_onGeometryChanged);
}

void SolverClient::setProgress(std::string progressText, double fraction) {
  m_progressText = std::move(progressText);
  m_progress = fraction;
  notify(m_callbacks.m_onProgress);
}

void SolverClient::busyChanged() {
  if (!busy() && (!m_progressText.empty() || m_progress >= 0)) setProgress({}, -1);
  notify(m_callbacks.m_onBusyChanged);
}

std::string findProjectRoot(const std::string& stored, const std::string& programFolder) {
  const auto hasSolver = [](const std::filesystem::path& folder) {
    std::error_code error;
    return std::filesystem::exists(folder / kServerScript, error);
  };
  if (!stored.empty() && hasSolver(std::filesystem::u8path(stored))) return stored;
  std::filesystem::path folder = std::filesystem::u8path(programFolder);
  while (folder.has_relative_path()) {
    folder = folder.parent_path();
    if (hasSolver(folder)) return folder.generic_u8string();
  }
  return stored;
}

ProcessSpec solverServer(const std::string& root, const std::string& python) {
  const std::filesystem::path base = std::filesystem::u8path(root);
  ProcessSpec spec;
  spec.m_program = python;
  std::error_code error;
  const std::filesystem::path packagedPython = base / "python/python.exe";
  if (python.empty() && std::filesystem::exists(packagedPython, error)) spec.m_program = packagedPython.generic_u8string();
  std::ifstream cache(base / "FEM3D-build/CMakeCache.txt");
  for (std::string line; spec.m_program.empty() && std::getline(cache, line);)
    for (const char* key : {"Python_EXECUTABLE:", "_Python_EXECUTABLE:"})
      if (line.rfind(key, 0) == 0) spec.m_program = line.substr(line.find('=') + 1);
  while (!spec.m_program.empty() && spec.m_program.back() == '\r') spec.m_program.pop_back();
  if (spec.m_program.empty()) spec.m_program = "python";
  spec.m_arguments = {(base / kServerScript).generic_u8string()};
  spec.m_workingDirectory = (base / "ThermalSolver").generic_u8string();   // relative export paths start here
  return spec;
}

}  // namespace workbench
