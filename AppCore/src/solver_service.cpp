#include "workbench/solver_service.h"

#include <filesystem>
#include <fstream>
#include <utility>

namespace workbench {
namespace {

bool isInternal(const std::string& tool) { return tool == "new_model" || tool == "delete_model" || tool == "export_geometry"; }

Json surfaceNames(const Json& model) {
  Json names = Json::array();
  if (!model.is_object()) return names;
  for (const Json& s : model.value("surfaces", Json::array())) {
    names.push_back(s.value("name", std::string()));
    for (const Json& alias : s.value("aliases", Json::array())) names.push_back(alias);
  }
  return names;
}

Json solidNames(const Json& model) {
  Json names = Json::array();
  if (!model.is_object()) return names;
  for (const Json& s : model.value("solids", Json::array()))
    if (s.is_object()) names.push_back(s.value("name", std::string()));
  return names;
}

}  // namespace

SolverService::SolverService(IPlatform& platform) : client_(platform) {
  client_.onReady = [this] { createModel(); };
  client_.onFailed = [this](const std::string& reason) { setState(State::Failed, reason); };
}

void SolverService::start(const ProcessSpec& server) {
  modelId_.clear();
  model_ = nullptr;
  modelMessage_.clear();
  ++connection_;
  geometryRevision_ = -1;
  geometryAsked_ = geometryStale_ = false;
  setGeometry({}, {});
  setState(State::Connecting, "Starting the solver...");
  client_.start(server);
  if (onModelChanged) onModelChanged();
}

void SolverService::stop() {
  client_.stop();
  setState(State::Stopped, {});
}

void SolverService::createModel() {
  client_.callTool("new_model", Json::object(), [this](const ToolResult& r) {
    if (!r.ok) return setState(State::Failed, r.text);
    modelId_ = r.data.value("model_id", std::string());
    setState(State::Ready, {});
    refreshModel({});
  });
}

void SolverService::run(const std::string& tool, Json arguments, Origin origin, McpClient::ToolCallback done) {
  const auto finish = [this, tool, origin, arguments, done = std::move(done)](const ToolResult& r) {
    activities_.push_back({origin, tool, arguments, r});
    if (onActivity) onActivity(activities_.back());
    if (done) done(r);
  };
  if (state_ != State::Ready) return finish({false, nullptr, "the solver is not connected"});
  if (isInternal(tool) || !arguments.is_object())
    return finish({false, nullptr, isInternal(tool) ? "unknown tool: " + tool : "the arguments must be a JSON object"});

  bool readOnly = false;
  for (const ToolDefinition& t : client_.tools())
    if (t.name == tool) readOnly = t.readOnly;
  arguments["model_id"] = modelId_;
  changeRunning(+1);
  client_.callTool(tool, arguments, [this, finish, tool, readOnly](const ToolResult& r) {
    if (r.ok && tool == "describe_model") {
      model_ = r.data;
      if (onModelChanged) onModelChanged();
    }
    if (readOnly || state_ != State::Ready) {
      changeRunning(-1);
      return finish(r);
    }
    refreshModel([this, finish, r] {        // also after an error: a failed tool may have changed something
      refreshGeometry();
      changeRunning(-1);
      finish(r);
    });
  });
}

void SolverService::refreshModel(std::function<void()> done) {
  client_.callTool("describe_model", {{"model_id", modelId_}}, [this, done = std::move(done)](const ToolResult& r) {
    model_ = r.ok ? r.data : Json(nullptr);
    modelMessage_ = r.ok ? std::string() : r.text;
    if (onModelChanged) onModelChanged();
    if (done) done();
  });
}

void SolverService::refreshGeometry() {
  if (state_ != State::Ready) return;
  bool supported = false;
  for (const ToolDefinition& t : client_.tools()) supported = supported || t.name == "export_geometry";
  if (!supported) return;
  if (geometryAsked_) {                     // one at a time: a chat can change the model many times in a row
    geometryStale_ = true;
    return;
  }
  geometryAsked_ = true;
  geometryStale_ = false;
  Json arguments = {{"model_id", modelId_}, {"known_revision", geometryRevision_}};
  client_.callTool("export_geometry", std::move(arguments), [this, connection = connection_](const ToolResult& r) {
    if (connection != connection_) return;
    geometryAsked_ = false;
    if (!r.ok) {
      geometryRevision_ = -1;
      setGeometry({}, r.text);
    } else if (r.data.contains("path")) {
      geometryRevision_ = r.data.value("revision", -1LL);
      setGeometry(r.data["path"].is_string() ? r.data["path"].get<std::string>() : std::string(), {});
    }
    if (geometryStale_) refreshGeometry();
  });
}

void SolverService::setGeometry(std::string file, std::string message) {
  if (file == geometryFile_ && message == geometryMessage_) return;
  geometryFile_ = std::move(file);
  geometryMessage_ = std::move(message);
  if (onGeometryChanged) onGeometryChanged();
}

void SolverService::changeRunning(int by) {
  const bool before = busy();
  running_ += by;
  if (before != busy() && onBusyChanged) onBusyChanged();
}

void SolverService::setState(State s, std::string message) {
  state_ = s;
  message_ = std::move(message);
  if (onStateChanged) onStateChanged();
}

ToolDefinition SolverService::adapt(ToolDefinition t) const {
  Json& schema = t.inputSchema;
  if (schema.contains("required")) {
    Json required = Json::array();
    for (const Json& r : schema["required"])
      if (r != "model_id") required.push_back(r);
    schema["required"] = std::move(required);
  }
  if (!schema.contains("properties")) return t;
  Json& properties = schema["properties"];
  properties.erase("model_id");
  const auto limit = [&](const char* argument, const Json& names) {
    if (properties.contains(argument) && !names.empty()) properties[argument]["enum"] = names;
  };
  const Json surfaces = surfaceNames(model_);
  limit("surface", surfaces);
  limit("from_surface", surfaces);
  limit("solid", solidNames(model_));
  return t;
}

std::string SolverService::surfaceGuide() const {
  std::string guide;
  if (!model_.is_object()) return guide;
  for (const Json& s : model_.value("surfaces", Json::array())) {
    guide += (guide.empty() ? "" : "; ") + s.value("name", std::string());
    for (const Json& alias : s.value("aliases", Json::array())) guide += " (also " + alias.get<std::string>() + ")";
    if (s.contains("center")) guide += ": center " + s["center"].dump();
  }
  return guide;
}

std::vector<ToolDefinition> SolverService::tools() const {
  std::vector<ToolDefinition> out;
  for (const ToolDefinition& t : client_.tools())
    if (!isInternal(t.name)) out.push_back(adapt(t));
  return out;
}

ToolDefinition SolverService::tool(const std::string& name) const {
  for (const ToolDefinition& t : client_.tools())
    if (t.name == name && !isInternal(name)) return adapt(t);
  return {};
}

ProcessSpec solverServer(const std::string& root, const std::string& python) {
  const std::filesystem::path base = std::filesystem::u8path(root);
  ProcessSpec spec;
  spec.program = python;
  std::ifstream cache(base / "FEM3D-build/CMakeCache.txt");
  for (std::string line; spec.program.empty() && std::getline(cache, line);)
    for (const char* key : {"Python_EXECUTABLE:", "_Python_EXECUTABLE:"})
      if (line.rfind(key, 0) == 0) spec.program = line.substr(line.find('=') + 1);
  while (!spec.program.empty() && spec.program.back() == '\r') spec.program.pop_back();
  if (spec.program.empty()) spec.program = "python";
  spec.arguments = {(base / "ThermalSolver/python/mcp_server.py").generic_u8string()};
  spec.workingDirectory = (base / "ThermalSolver").generic_u8string();     // relative export paths start here
  return spec;
}

}  // namespace workbench
