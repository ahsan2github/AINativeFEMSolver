#pragma once
// The one door to the solver process (ThermalSolver/python/server.py, which describes the messages). The process runs the
// tools of the forms, and the chat with the language model, on the same model.
//
// The process may end at any time without harm to the application: the client keeps what is needed to start it again, with the
// same model and conversation. Only results are lost.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "llama_server.h"
#include "ports.h"
#include "tool.h"

namespace workbench {

enum class Origin { User, Assistant };

struct Activity {
  Origin m_origin = Origin::User;
  std::string m_tool;
  Json m_arguments;
  ToolResult m_result;
};

class SolverClient {
public:
  enum class State { Stopped, Connecting, Ready, Failed };
  using ToolCallback = std::function<void(const ToolResult&)>;

  static constexpr int kCancelGraceMs = 5000;    // a solve that has not stopped by then is ended with its process

  explicit SolverClient(IPlatform& platform) : m_platform(platform) {}
  ~SolverClient() { close(); }

  struct Callbacks {
    std::function<void()> m_onStateChanged;
    std::function<void()> m_onModelChanged;                // model(), modelMessage() and tools() are new
    std::function<void()> m_onGeometryChanged;             // geometryFile() or geometryMessage() is new
    std::function<void()> m_onBusyChanged;                 // busy() or cancellable()
    std::function<void()> m_onProgress;                    // progressText() and progress()
    std::function<void(const Activity&)> m_onActivity;     // a tool call has finished
    // Chat
    std::function<void(const std::string&)> m_onText;      // piece of the answer
    std::function<void(const std::string&)> m_onThinking;  // piece of the reasoning
    std::function<void(const std::string& tool, const std::string& arguments)> m_onToolStarted;
    std::function<void(const std::string& tool, const ToolResult&)> m_onToolFinished;
    std::function<void(const std::string& error)> m_onChatFinished;    // error empty: answered or stopped
  } m_callbacks;

  void start(const ProcessSpec& server);         // with an empty model; the conversation goes on
  void stop();
  State state() const { return m_state; }
  const std::string& message() const { return m_message; }     // when Ready: what a restart has changed, or empty

  // ---- tools ----
  void run(const std::string& tool, Json arguments, ToolCallback done = {});   // 'done' runs once, with model() up to date
  void cancel();                                 // the calls of run(); those of the chat end with stopChat()
  bool busy() const { return !m_calls.empty() || m_chatTool; }
  bool cancellable() const { return !m_calls.empty(); }
  const std::string& progressText() const { return m_progressText; }     // of the running tool; may be empty
  double progress() const { return m_progress; }                          // 0 to 1; negative: unknown

  const Json& model() const { return m_model; }                          // the describe_model result; null without a model
  const Json& pendingSurfaces() const { return m_pendingSurfaces; }      // CAD surfaces named before meshing
  const std::string& resultsFolder() const { return m_resultsFolder; }   // temporary folder of the latest analysis results
  const std::string& modelMessage() const { return m_modelMessage; }     // what to do next while there is no model
  // The shape of the current model for a 3D view, in mm: a .brep or .obj file, valid until the next change.
  // Empty: there is nothing to show; geometryMessage() may say why.
  // When a CAD part has been meshed, meshFile() holds its outer surface as .obj in mm to overlay on top.
  const std::string& geometryFile() const { return m_geometryFile; }
  const std::string& meshFile() const { return m_meshFile; }
  const std::string& geometryMessage() const { return m_geometryMessage; }
  const std::vector<Activity>& activities() const { return m_activities; }
  const std::vector<ToolDefinition>& tools() const { return m_tools; }
  ToolDefinition tool(const std::string& name) const;

  // ---- chat ----
  void sendChat(const ChatEndpoint& endpoint, const std::string& text);
  void stopChat();
  void clearChat();                              // forget the conversation, keep the model
  bool chatRunning() const { return m_chatRunning; }

private:
  struct Call {
    std::string m_tool;
    Json m_arguments;
    ToolCallback m_done;
  };
  void launch(std::string message);
  void close();
  void lost(const std::string& error);           // the process ended, or has to
  void send(const Json& message);
  void receive(const std::string& line);
  void receiveModel(const Json& message);
  void receiveChat(const std::string& type, const Json& message);
  void finish(Activity activity, const ToolCallback& done);
  void finishChat(const std::string& error);
  void setState(State state, std::string message);
  void setGeometry(std::string file, std::string meshFile, std::string message);
  void setProgress(std::string text, double fraction);
  void busyChanged();
  void later(int milliseconds, std::function<void()> task);    // not if the process was replaced meanwhile

  IPlatform& m_platform;
  ProcessSpec m_server;
  std::unique_ptr<IProcess> m_process;
  std::shared_ptr<int> m_connection;             // expires with each process
  std::string m_lastLog;
  State m_state = State::Stopped;
  std::string m_message;
  std::string m_restartReason;                   // empty: a normal start

  std::map<int, Call> m_calls;                   // of run(), without an answer yet
  int m_nextId = 1;
  std::string m_progressText;
  double m_progress = -1;
  Json m_model;
  Json m_pendingSurfaces = Json::array();
  std::string m_resultsFolder;
  std::string m_modelMessage;
  std::vector<ToolDefinition> m_tools;
  std::string m_geometryFile, m_meshFile, m_geometryMessage;
  std::vector<Activity> m_activities;

  bool m_chatRunning = false;
  bool m_chatTool = false;                       // the chat is running a tool
  int m_chatTools = 0;                           // how many it has run
  int m_chat = 0;                                // number of the newest chat; events of older ones are late

  // What a new process needs to continue
  Json m_modelCalls = Json::array();
  Json m_history = Json::array();
};

// The FEMi3D folder, which contains the solver and the mesher: 'stored' (from the settings) if the solver is there, else the
// nearest folder above the program that has it. That is the unpacked zip, or the source folder if the program was built in
// FEM3D-build. Without any, 'stored'.
std::string findProjectRoot(const std::string& stored, const std::string& programFolder);

// How to start the solver process in the FEMi3D folder 'root'. An empty 'python' means: the interpreter the solver module was
// built for, which is the only one that can load it. In the unpacked zip that is root/python/python.exe, for a developer it is
// read from the solver's CMake cache.
ProcessSpec solverServer(const std::string& root, const std::string& python = {});

}  // namespace workbench
