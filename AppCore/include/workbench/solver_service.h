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
  Origin origin = Origin::User;
  std::string tool;
  Json arguments;
  ToolResult result;
};

class SolverService {
public:
  enum class State { Stopped, Connecting, Ready, Failed };

  explicit SolverService(IPlatform& platform);

  std::function<void()> onStateChanged;
  std::function<void()> onModelChanged;                    // model() or modelMessage() is new
  std::function<void()> onGeometryChanged;                 // geometryFile() or geometryMessage() is new
  std::function<void()> onBusyChanged;
  std::function<void(const Activity&)> onActivity;         // a tool call has finished

  void start(const ProcessSpec& server);
  void stop();
  State state() const { return state_; }
  const std::string& message() const { return message_; }
  const std::string& instructions() const { return client_.instructions(); }
  bool busy() const { return running_ > 0; }

  // Runs a tool on the current model. 'done' runs once, after model() has been brought up to date.
  void run(const std::string& tool, Json arguments, Origin origin, McpClient::ToolCallback done = {});

  const Json& model() const { return model_; }             // the last describe_model result; null without a model
  const std::string& modelMessage() const { return modelMessage_; }   // what to do next while there is no model
  // The shape of the current model for a 3D view, in mm: a .brep or .obj file, valid until the next change.
  // Empty: there is nothing to show; geometryMessage() may say why.
  const std::string& geometryFile() const { return geometryFile_; }
  const std::string& geometryMessage() const { return geometryMessage_; }
  const std::vector<Activity>& activities() const { return activities_; }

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

  McpClient client_;
  State state_ = State::Stopped;
  std::string message_;
  std::string modelId_;
  Json model_;
  std::string modelMessage_;
  std::vector<Activity> activities_;
  int running_ = 0;
  std::string geometryFile_, geometryMessage_;
  long long geometryRevision_ = -1;
  bool geometryAsked_ = false;                             // an export is on its way ...
  bool geometryStale_ = false;                             // ... but the model has changed since
  int connection_ = 0;                                     // tells late replies of an earlier server apart
};

// How to start the MCP server of the solver in the FEM3D folder 'root'. An empty 'python' means: the interpreter the
// solver module was built for, which is the only one that can load it (read from the solver's CMake cache).
ProcessSpec solverServer(const std::string& root, const std::string& python = {});

}  // namespace workbench
