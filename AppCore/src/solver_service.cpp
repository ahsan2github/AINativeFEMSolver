#include "workbench/solver_service.h"

#include <filesystem>
#include <fstream>
#include <utility>

namespace workbench {
namespace {

constexpr const char* kServerScript = "ThermalSolver/python/mcp_server.py";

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

SolverService::SolverService(IPlatform& platform) : m_client(platform) {
  m_client.m_onReady = [this] { createModel(); };
  m_client.m_onFailed = [this](const std::string& reason) { setState(State::Failed, reason); };
}

void SolverService::start(const ProcessSpec& server) {
  m_modelId.clear();
  m_model = nullptr;
  m_modelMessage.clear();
  ++m_connection;
  m_geometryRevision = -1;
  m_geometryAsked = m_geometryStale = false;
  setGeometry({}, {});
  setState(State::Connecting, "Starting the solver...");
  m_client.start(server);
  if (m_onModelChanged) m_onModelChanged();
}

void SolverService::stop() {
  m_client.stop();
  setState(State::Stopped, {});
}

void SolverService::createModel() {
  m_client.callTool("new_model", Json::object(), [this](const ToolResult& result) {
    if (!result.m_ok) return setState(State::Failed, result.m_text);
    m_modelId = result.m_data.value("model_id", std::string());
    setState(State::Ready, {});
    refreshModel({});
  });
}

void SolverService::run(const std::string& tool, Json arguments, Origin origin, McpClient::ToolCallback done) {
  const Activity call{origin, tool, arguments, {}};         // what was asked, without the model_id

  // 1. Refuse what cannot be sent.
  std::string problem;
  if (m_state != State::Ready) problem = "the solver is not connected";
  else if (isInternal(tool)) problem = "unknown tool: " + tool;
  else if (!arguments.is_object()) problem = "the arguments must be a JSON object";
  if (!problem.empty()) return finish(call, {false, nullptr, problem}, done);

  // 2. Send it. This returns at once; the lambda runs later, when the solver has answered.
  arguments["model_id"] = m_modelId;
  changeRunning(+1);
  m_client.callTool(tool, arguments, [this, call, done](const ToolResult& result) {
    const auto end = [this, call, done, result] {
      changeRunning(-1);
      finish(call, result, done);
    };
    // 3. Bring the model up to date first, also after an error: a failed tool may have changed something.
    if (m_state != State::Ready || isReadOnly(call.m_tool)) return end();
    refreshModel([this, end] {
      refreshGeometry();
      end();
    });
  });
}

void SolverService::finish(Activity call, const ToolResult& result, const McpClient::ToolCallback& done) {
  call.m_result = result;
  m_activities.push_back(std::move(call));
  if (m_onActivity) m_onActivity(m_activities.back());
  if (done) done(result);
}

bool SolverService::isReadOnly(const std::string& tool) const {
  for (const ToolDefinition& definition : m_client.tools())
    if (definition.m_name == tool) return definition.m_readOnly;
  return false;
}

void SolverService::refreshModel(std::function<void()> done) {
  m_client.callTool("describe_model", {{"model_id", m_modelId}}, [this, done = std::move(done)](const ToolResult& result) {
    m_model = result.m_ok ? result.m_data : Json(nullptr);
    m_modelMessage = result.m_ok ? std::string() : result.m_text;
    if (m_onModelChanged) m_onModelChanged();
    if (done) done();
  });
}

void SolverService::refreshGeometry() {
  if (m_state != State::Ready) return;
  bool supported = false;
  for (const ToolDefinition& definition : m_client.tools()) supported = supported || definition.m_name == "export_geometry";
  if (!supported) return;
  if (m_geometryAsked) {                    // one at a time: a chat can change the model many times in a row
    m_geometryStale = true;
    return;
  }
  m_geometryAsked = true;
  m_geometryStale = false;
  Json arguments = {{"model_id", m_modelId}, {"known_revision", m_geometryRevision}};
  m_client.callTool("export_geometry", std::move(arguments), [this, connection = m_connection](const ToolResult& result) {
    if (connection != m_connection) return;
    m_geometryAsked = false;
    if (!result.m_ok) {
      m_geometryRevision = -1;
      setGeometry({}, result.m_text);
    } else if (result.m_data.contains("path")) {
      m_geometryRevision = result.m_data.value("revision", -1LL);
      setGeometry(result.m_data["path"].is_string() ? result.m_data["path"].get<std::string>() : std::string(), {});
    }
    if (m_geometryStale) refreshGeometry();
  });
}

void SolverService::setGeometry(std::string file, std::string message) {
  if (file == m_geometryFile && message == m_geometryMessage) return;
  m_geometryFile = std::move(file);
  m_geometryMessage = std::move(message);
  if (m_onGeometryChanged) m_onGeometryChanged();
}

void SolverService::changeRunning(int by) {
  const bool before = busy();
  m_running += by;
  if (before != busy() && m_onBusyChanged) m_onBusyChanged();
}

void SolverService::setState(State state, std::string message) {
  m_state = state;
  m_message = std::move(message);
  if (m_onStateChanged) m_onStateChanged();
}

ToolDefinition SolverService::adapt(ToolDefinition definition) const {
  Json& schema = definition.m_inputSchema;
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
  const Json surfaces = surfaceNames(m_model);
  limit("surface", surfaces);
  limit("from_surface", surfaces);
  limit("solid", solidNames(m_model));
  return definition;
}

std::string SolverService::surfaceGuide() const {
  std::string guide;
  if (!m_model.is_object()) return guide;
  for (const Json& surface : m_model.value("surfaces", Json::array())) {
    guide += (guide.empty() ? "" : "; ") + surface.value("name", std::string());
    for (const Json& alias : surface.value("aliases", Json::array())) guide += " (also " + alias.get<std::string>() + ")";
    if (surface.contains("center")) guide += ": center " + surface["center"].dump();
  }
  return guide;
}

std::vector<ToolDefinition> SolverService::tools() const {
  std::vector<ToolDefinition> out;
  for (const ToolDefinition& definition : m_client.tools())
    if (!isInternal(definition.m_name)) out.push_back(adapt(definition));
  return out;
}

ToolDefinition SolverService::tool(const std::string& name) const {
  for (const ToolDefinition& definition : m_client.tools())
    if (definition.m_name == name && !isInternal(name)) return adapt(definition);
  return {};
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
