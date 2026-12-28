#pragma once
// The one door to the solver. GUI buttons and the assistant both go through run(), so they work on the same model
// and share one activity list. Hides the MCP model_id from both.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "mcp_client.h"

namespace workbench {

enum class Origin { User, Assistant };

struct Activity {
  Origin m_origin = Origin::User;
  std::string m_tool;
  Json m_arguments;
  ToolResult m_result;
};

class SolverService {
public:
  enum class State { Stopped, Connecting, Ready, Failed };

  explicit SolverService(IPlatform& platform);

  std::function<void()> m_onStateChanged;
  std::function<void()> m_onModelChanged;                  // model() or modelMessage() is new
  std::function<void()> m_onGeometryChanged;               // geometryFile() or geometryMessage() is new
  std::function<void()> m_onBusyChanged;
  std::function<void(const Activity&)> m_onActivity;       // a tool call has finished

  void start(const ProcessSpec& server);
  void stop();
  State state() const { return m_state; }
  const std::string& message() const { return m_message; }
  const std::string& instructions() const { return m_client.instructions(); }
  bool busy() const { return m_running > 0; }

  // Runs a tool on the current model. 'done' runs once, after model() has been brought up to date.
  void run(const std::string& tool, Json arguments, Origin origin, McpClient::ToolCallback done = {});

  const Json& model() const { return m_model; }            // the last describe_model result; null without a model
  const std::string& modelMessage() const { return m_modelMessage; }  // what to do next while there is no model
  // The shape of the current model for a 3D view, in mm: a .brep or .obj file, valid until the next change.
  // Empty: there is nothing to show; geometryMessage() may say why.
  const std::string& geometryFile() const { return m_geometryFile; }
  const std::string& geometryMessage() const { return m_geometryMessage; }
  const std::vector<Activity>& activities() const { return m_activities; }

  // Tool definitions without model_id; surface and solid arguments list the names that exist now.
  std::vector<ToolDefinition> tools() const;
  ToolDefinition tool(const std::string& name) const;      // empty name: there is no such tool

  // "xmin (also left): center (0, 0.01, 0.01); ..." so that a language model does not have to guess which is which.
  std::string surfaceGuide() const;

private:
  void setState(State state, std::string message);
  void createModel();
  void finish(Activity call, const ToolResult& result, const McpClient::ToolCallback& done);   // record it, then answer
  bool isReadOnly(const std::string& tool) const;
  void refreshModel(std::function<void()> done);
  void refreshGeometry();
  void setGeometry(std::string file, std::string message);
  void changeRunning(int by);
  ToolDefinition adapt(ToolDefinition definition) const;

  McpClient m_client;
  State m_state = State::Stopped;
  std::string m_message;
  std::string m_modelId;
  Json m_model;
  std::string m_modelMessage;
  std::vector<Activity> m_activities;
  int m_running = 0;
  std::string m_geometryFile, m_geometryMessage;
  long long m_geometryRevision = -1;
  bool m_geometryAsked = false;                            // an export is on its way ...
  bool m_geometryStale = false;                            // ... but the model has changed since
  int m_connection = 0;                                    // tells late replies of an earlier server apart
};

// The FEM3D folder, which contains the solver and the mesher: 'stored' (from the settings) if the solver is there, else the
// nearest folder above the program that has it. That is the unpacked zip, or the source folder if the program was built in
// FEM3D-build. Without any, 'stored'.
std::string findProjectRoot(const std::string& stored, const std::string& programFolder);

// How to start the MCP server of the solver in the FEM3D folder 'root'. An empty 'python' means: the interpreter the
// solver module was built for, which is the only one that can load it. In the unpacked zip that is root/python/python.exe,
// for a developer it is read from the solver's CMake cache.
ProcessSpec solverServer(const std::string& root, const std::string& python = {});

}  // namespace workbench
