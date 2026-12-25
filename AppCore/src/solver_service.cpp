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
  for (const Json& surface : model.value("surfaces", Json::array())) {
    names.push_back(surface.value("name", std::string()));
    for (const Json& alias : surface.value("aliases", Json::array())) names.push_back(alias);
  }
  return names;
}

Json solidNames(const Json& model) {
  Json names = Json::array();
  if (!model.is_object()) return names;
  for (const Json& solid : model.value("solids", Json::array()))
    if (solid.is_object()) names.push_back(solid.value("name", std::string()));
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
  client_.callTool("new_model", Json::object(), [this](const ToolResult& result) {
    if (!result.ok) return setState(State::Failed, result.text);
    modelId_ = result.data.value("model_id", std::string());
    setState(State::Ready, {});
    refreshModel({});
  });
}

void SolverService::run(const std::string& tool, Json arguments, Origin origin, McpClient::ToolCallback done) {
  const Activity call{origin, tool, arguments, {}};         // what was asked, without the model_id

  // 1. Refuse what cannot be sent.
  std::string problem;
  if (state_ != State::Ready) problem = "the solver is not connected";
  else if (isInternal(tool)) problem = "unknown tool: " + tool;
  else if (!arguments.is_object()) problem = "the arguments must be a JSON object";
  if (!problem.empty()) return finish(call, {false, nullptr, problem}, done);

  // 2. Send it. This returns at once; the lambda runs later, when the solver has answered.
  arguments["model_id"] = modelId_;
  changeRunning(+1);
  client_.callTool(tool, arguments, [this, call, done](const ToolResult& result) {
    const auto end = [this, call, done, result] {
      changeRunning(-1);
      finish(call, result, done);
    };
    // 3. Bring the model up to date first, also after an error: a failed tool may have changed something.
    if (state_ != State::Ready || isReadOnly(call.tool)) return end();
    refreshModel([this, end] {
      refreshGeometry();
      end();
    });
  });
}

void SolverService::finish(Activity call, const ToolResult& result, const McpClient::ToolCallback& done) {
  call.result = result;
  activities_.push_back(std::move(call));
  if (onActivity) onActivity(activities_.back());
  if (done) done(result);
}

bool SolverService::isReadOnly(const std::string& tool) const {
  for (const ToolDefinition& definition : client_.tools())
    if (definition.name == tool) return definition.readOnly;
  return false;
}

void SolverService::refreshModel(std::function<void()> done) {
  client_.callTool("describe_model", {{"model_id", modelId_}}, [this, done = std::move(done)](const ToolResult& result) {
    model_ = result.ok ? result.data : Json(nullptr);
    modelMessage_ = result.ok ? std::string() : result.text;
    if (onModelChanged) onModelChanged();
    if (done) done();
  });
}

void SolverService::refreshGeometry() {
  if (state_ != State::Ready) return;
  bool supported = false;
  for (const ToolDefinition& definition : client_.tools()) supported = supported || definition.name == "export_geometry";
  if (!supported) return;
  if (geometryAsked_) {                     // one at a time: a chat can change the model many times in a row
    geometryStale_ = true;
    return;
  }
  geometryAsked_ = true;
  geometryStale_ = false;
  Json arguments = {{"model_id", modelId_}, {"known_revision", geometryRevision_}};
  client_.callTool("export_geometry", std::move(arguments), [this, connection = connection_](const ToolResult& result) {
    if (connection != connection_) return;
    geometryAsked_ = false;
    if (!result.ok) {
      geometryRevision_ = -1;
      setGeometry({}, result.text);
    } else if (result.data.contains("path")) {
      geometryRevision_ = result.data.value("revision", -1LL);
      setGeometry(result.data["path"].is_string() ? result.data["path"].get<std::string>() : std::string(), {});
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

void SolverService::setState(State state, std::string message) {
  state_ = state;
  message_ = std::move(message);
  if (onStateChanged) onStateChanged();
}

ToolDefinition SolverService::adapt(ToolDefinition definition) const {
  Json& schema = definition.inputSchema;
  if (schema.contains("required")) {
    Json required = Json::array();
    for (const Json& argument : schema["required"])
      if (argument != "model_id") required.push_back(argument);
    schema["required"] = std::move(required);
  }
  if (!schema.contains("properties")) return definition;
  Json& properties = schema["properties"];
  properties.erase("model_id");
  const auto limit = [&](const char* argument, const Json& names) {
    if (properties.contains(argument) && !names.empty()) properties[argument]["enum"] = names;
  };
  const Json surfaces = surfaceNames(model_);
  limit("surface", surfaces);
  limit("from_surface", surfaces);
  limit("solid", solidNames(model_));
  return definition;
}

std::string SolverService::surfaceGuide() const {
  std::string guide;
  if (!model_.is_object()) return guide;
  for (const Json& surface : model_.value("surfaces", Json::array())) {
    guide += (guide.empty() ? "" : "; ") + surface.value("name", std::string());
    for (const Json& alias : surface.value("aliases", Json::array())) guide += " (also " + alias.get<std::string>() + ")";
    if (surface.contains("center")) guide += ": center " + surface["center"].dump();
  }
  return guide;
}

std::vector<ToolDefinition> SolverService::tools() const {
  std::vector<ToolDefinition> out;
  for (const ToolDefinition& definition : client_.tools())
    if (!isInternal(definition.name)) out.push_back(adapt(definition));
  return out;
}

ToolDefinition SolverService::tool(const std::string& name) const {
  for (const ToolDefinition& definition : client_.tools())
    if (definition.name == name && !isInternal(name)) return adapt(definition);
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
