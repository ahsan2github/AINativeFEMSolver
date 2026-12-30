// Tests of the core with a fake platform: no Qt, no processes, no network.
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <utility>

#include "workbench/commands.h"
#include "workbench/form.h"
#include "workbench/llama_server.h"
#include "workbench/solver_client.h"

using namespace workbench;

static int failures = 0;
#define CHECK(x) \
  do { if (!(x)) { ++failures; std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; } } while (0)

// Answers like the solver process: a tool 'grid' makes a model, 'look' only reads, 'solve' answers when the test says so.
struct FakePlatform : IPlatform {
  struct Server : IProcess {
    FakePlatform& m_platform;
    explicit Server(FakePlatform& platform) : m_platform(platform) {}
    void start(const ProcessSpec&) override {
      ++m_platform.m_starts;
      m_platform.say(m_platform.modelMessage(false));
      m_platform.say({{"type", "ready"}});
    }
    void stop() override { m_platform.m_server = nullptr; }
    void writeLine(const std::string& line) override {
      const Json message = Json::parse(line);
      m_platform.m_sent.push_back(message);
      m_platform.answer(message);
    }
  };

  Server* m_server = nullptr;
  int m_starts = 0;
  bool m_answersRestore = true;
  std::vector<Json> m_sent;
  std::deque<std::function<void()>> m_tasks;
  std::vector<std::function<void()>> m_timers;

  // The line arrives later, if this process still runs then.
  void say(const Json& message) {
    m_tasks.push_back([this, server = m_server, text = message.dump()] { if (server && m_server == server) server->m_onOutputLine(text); });
  }
  static Json modelMessage(bool grid) {
    Json tools = Json::parse(R"([{"name":"grid","description":"Makes it","parameters":{"properties":{"size":{}}},"read_only":false},
      {"name":"look","description":"","parameters":{},"read_only":true},{"name":"solve","description":"","parameters":{},"read_only":false}])");
    Json message = {{"type", "model"}, {"model", nullptr}, {"message", "call grid first"}, {"tools", tools},
                    {"pending_surfaces", Json::array({{{"name", "pre_face"}, {"faces", 1}}})},
                    {"results_folder", grid ? "C:/temp/fem3d_run_1" : ""}};
    if (grid) message["model"] = {{"nodes", 8}}, message.erase("message");
    return message;
  }
  void answer(const Json& message) {
    if (message["type"] == "restore" && m_answersRestore) {
      say(modelMessage(!message["calls"].empty()));
      say({{"type", "restored"}, {"errors", Json::array()}});
    }
    if (message["type"] != "call" || message["name"] == "solve") return;
    if (message["name"] == "grid") {
      say(modelMessage(true));
      say({{"type", "geometry"}, {"path", "shape_" + std::to_string(message["id"].get<int>()) + ".brep"},
           {"mesh_path", "mesh_" + std::to_string(message["id"].get<int>()) + ".obj"}, {"message", ""}});
    }
    say({{"type", "reply"}, {"id", message["id"]}, {"ok", true}, {"result", {{"nodes", 8}}}});
  }
  int count(const char* type) const {
    int found = 0;
    for (const Json& message : m_sent) found += message["type"] == type;
    return found;
  }

  std::unique_ptr<IProcess> createProcess() override {
    auto started = std::make_unique<Server>(*this);
    m_server = started.get();
    return started;
  }
  std::unique_ptr<IHttpCall> send(const HttpRequest&, HttpHandlers) override { return nullptr; }
  void runLater(int ms, std::function<void()> task) override {
    if (ms == 0) m_tasks.push_back(std::move(task));
    else m_timers.push_back(std::move(task));
  }
  int freeTcpPort() override { return 1; }
  void run() {
    while (!m_tasks.empty()) {
      auto task = std::move(m_tasks.front());
      m_tasks.pop_front();
      task();
    }
  }
  void timePasses() {
    for (const auto& timer : std::exchange(m_timers, {})) timer();
    run();
  }
};

using State = SolverClient::State;

static void testTools() {
  FakePlatform platform;
  SolverClient solver(platform);
  int geometries = 0;
  solver.m_callbacks.m_onGeometryChanged = [&] { ++geometries; };
  std::string early;
  solver.run("grid", Json::object(), [&](const ToolResult& result) { early = result.m_text; });
  CHECK(early == "the solver is not connected");
  solver.start({});
  CHECK(solver.state() == State::Connecting);
  platform.run();
  CHECK(solver.state() == State::Ready && platform.count("restore") == 0);
  CHECK(solver.modelMessage() == "call grid first" && solver.tools().size() == 3 && solver.tool("look").m_readOnly);
  CHECK(solver.tool("grid").m_inputSchema["properties"].contains("size") && solver.tool("none").m_name.empty());
  bool done = false;
  solver.run("grid", {{"size", 1}}, [&](const ToolResult& result) {
    done = result.m_ok;
    CHECK(solver.model().is_object());                                         // already up to date
  });
  CHECK(solver.busy() && solver.cancellable());
  platform.run();
  CHECK(done && !solver.busy() && geometries == 1 && !solver.geometryFile().empty() && !solver.meshFile().empty());
  CHECK(solver.resultsFolder() == "C:/temp/fem3d_run_1" && solver.pendingSurfaces().size() == 1);
  CHECK(solver.activities().back().m_tool == "grid" && solver.activities().back().m_origin == Origin::User);
  solver.stop();
  CHECK(solver.state() == State::Stopped);
}

static void testProgressAndCancel() {
  FakePlatform platform;
  SolverClient solver(platform);
  solver.start({});
  platform.run();
  std::string error;
  solver.run("solve", Json::object(), [&](const ToolResult& result) { error = result.m_text; });
  platform.say({{"type", "progress"}, {"text", "Time step 1"}, {"fraction", 0.25}});
  platform.run();
  CHECK(solver.progressText() == "Time step 1" && solver.progress() == 0.25);
  platform.say({{"type", "progress"}, {"text", "Meshing"}, {"fraction", nullptr}});
  platform.run();
  CHECK(solver.progress() < 0);
  solver.cancel();
  CHECK(platform.m_sent.back() == Json({{"type", "cancel"}, {"id", 1}}));
  platform.say({{"type", "reply"}, {"id", 1}, {"ok", false}, {"error", "cancelled by the user"}});
  platform.run();
  CHECK(error == "cancelled by the user" && !solver.busy() && solver.progressText().empty());
  platform.timePasses();
  CHECK(platform.m_starts == 1);                                               // it stopped in time: no restart
}

// A solve that does not listen is ended with its process, and the user gets the model back.
static void testCancelThatHangs() {
  FakePlatform platform;
  SolverClient solver(platform);
  solver.start({});
  platform.run();
  solver.run("grid", {{"size", 1}});
  solver.run("look", Json::object());
  platform.run();
  int answers = 0;
  solver.run("solve", Json::object(), [&](const ToolResult& result) { answers += result.m_text == "cancelled by the user"; });
  solver.cancel();
  platform.run();
  CHECK(answers == 0);
  platform.timePasses();
  CHECK(answers == 1 && platform.m_starts == 2 && solver.state() == State::Ready && !solver.busy());
  CHECK(solver.model().is_object() && !solver.message().empty());
  CHECK(platform.m_sent.back()["calls"] == Json::parse(R"([{"name":"grid","arguments":{"size":1}}])"));      // not the look
}

static void testCrash() {
  FakePlatform platform;
  SolverClient solver(platform);
  solver.start({});
  platform.run();
  solver.run("grid", {{"size", 1}});
  platform.run();
  int answers = 0;
  solver.run("solve", Json::object(), [&](const ToolResult& result) { answers += !result.m_ok; });
  platform.m_server->m_onExit("it crashed");
  CHECK(answers == 1 && solver.state() == State::Connecting && !solver.busy());
  platform.run();
  CHECK(solver.state() == State::Ready && solver.message().find("it crashed") != std::string::npos);
  CHECK(platform.m_starts == 2 && solver.model().is_object());
  solver.run("look", Json::object());
  CHECK(solver.message().empty());

  // A model that crashes the solver while it is rebuilt must not cause an endless loop.
  platform.m_answersRestore = false;
  platform.m_server->m_onExit("it crashed");
  platform.run();
  CHECK(solver.state() == State::Connecting && platform.m_starts == 3);
  platform.m_server->m_onExit("again");
  platform.run();
  CHECK(solver.state() == State::Failed && solver.message() == "again" && platform.m_starts == 3);

  // The user's own restart begins with an empty model.
  solver.start({});
  platform.run();
  CHECK(solver.state() == State::Ready && !solver.model().is_object());

  FakePlatform broken;                                                         // it never starts
  SolverClient other(broken);
  other.start({});
  broken.m_server->m_onErrorLine("no module");
  broken.m_server->m_onExit("exit code 1");
  broken.run();
  CHECK(other.state() == State::Failed && other.message() == "exit code 1: no module" && broken.m_starts == 1);
}

static void testStopWhileConnecting() {
  FakePlatform platform;
  SolverClient solver(platform);
  solver.start({});
  solver.stop();
  platform.run();
  CHECK(solver.state() == State::Stopped);
}

static void testChat() {
  FakePlatform platform;
  SolverClient solver(platform);
  std::string text, error = "unset", tool;
  solver.m_callbacks.m_onText = [&](const std::string& piece) { text += piece; };
  solver.m_callbacks.m_onToolFinished = [&](const std::string& name, const ToolResult& result) { tool = name + (result.m_ok ? " ok" : " failed"); };
  solver.m_callbacks.m_onChatFinished = [&](const std::string& message) { error = message; };
  solver.start({});
  platform.run();

  ChatEndpoint endpoint;
  endpoint.m_baseUrl = "http://127.0.0.1:5";
  solver.sendChat(endpoint, "solve it");
  CHECK(solver.chatRunning() && platform.m_sent.back()["endpoint"]["base_url"] == "http://127.0.0.1:5");
  const Json question = {{"role", "user"}, {"content", "solve it"}};
  platform.say({{"type", "message"}, {"chat", 1}, {"message", question}});
  platform.say({{"type", "tool_started"}, {"chat", 1}, {"name", "grid"}, {"arguments", "{}"}});
  platform.run();
  CHECK(solver.busy() && !solver.cancellable());
  platform.say({{"type", "tool_finished"}, {"chat", 1}, {"name", "grid"}, {"arguments", {{"size", 3}}}, {"ok", true}, {"result", Json::object()}});
  platform.say({{"type", "text"}, {"chat", 1}, {"text", "300 K"}});
  platform.say({{"type", "chat_finished"}, {"chat", 1}, {"error", ""}});
  platform.run();
  CHECK(text == "300 K" && error.empty() && tool == "grid ok" && !solver.chatRunning() && !solver.busy());
  CHECK(solver.activities().back().m_origin == Origin::Assistant);

  // The solver crashes in a tool of the chat: the new process gets the model and the conversation.
  solver.sendChat(endpoint, "again");
  platform.say({{"type", "tool_started"}, {"chat", 2}, {"name", "solve"}, {"arguments", "{}"}});
  platform.run();
  platform.m_server->m_onExit("it crashed");
  CHECK(!solver.chatRunning() && !solver.busy() && error.find("it crashed") != std::string::npos);
  platform.run();
  const Json restore = platform.m_sent.back();
  CHECK(restore["type"] == "restore" && restore["history"] == Json::array({question}) && restore["calls"].size() == 1);

  // Stop during a tool that does not end.
  solver.sendChat(endpoint, "long");
  platform.say({{"type", "tool_started"}, {"chat", 3}, {"name", "solve"}, {"arguments", "{}"}});
  platform.run();
  solver.stopChat();
  CHECK(platform.m_sent.back()["type"] == "stop" && solver.chatRunning());
  platform.timePasses();
  CHECK(!solver.chatRunning() && platform.m_starts == 3 && solver.state() == State::Ready);

  // A cleared conversation: its late events are ignored, and it is not restored.
  text.clear();
  solver.sendChat(endpoint, "forget this");
  solver.clearChat();
  CHECK(!solver.chatRunning() && platform.m_sent.back()["type"] == "clear");
  platform.say({{"type", "text"}, {"chat", 4}, {"text", "late"}});
  platform.say({{"type", "message"}, {"chat", 4}, {"message", question}});
  platform.run();
  CHECK(text.empty());
  platform.m_server->m_onExit("it crashed");
  platform.run();
  CHECK(platform.m_sent.back()["history"].empty());
}

static void testForm() {
  ToolDefinition tool;
  tool.m_inputSchema = Json::parse(R"({"properties":{"size":{"type":"array","minItems":3,"maxItems":3},"element_size":{"type":"number"},
    "n":{"type":"integer","default":1},"quadratic":{"type":"boolean","default":true},"axis":{"type":"string","enum":["x","y"]}},
    "required":["size","element_size"]})");
  const auto fields = formFields(tool);
  CHECK(fields.size() == 5 && fields[0].m_count == 3 && fields[1].m_label == "Element size" && fields[2].m_defaultText == "1");
  CHECK(fields[3].m_kind == FieldKind::Boolean && fields[3].m_defaultText == "true" && fields[4].m_choices.size() == 2);
  auto result = readForm(fields, {{"size", "[0.1, 0.02 ,1e-2]"}, {"element_size", " 5e-3 "}, {"n", "2"}, {"quadratic", "false"}});
  CHECK(result.ok() && result.m_arguments.dump() == R"({"size":[0.1,0.02,0.01],"element_size":0.005,"n":2,"quadratic":false})");
  result = readForm(fields, {{"size", "1,2"}, {"element_size", "5mm"}, {"n", "1.5"}});
  CHECK(result.m_errors.size() == 3);
  result = readForm(fields, {});
  CHECK(result.m_errors.size() == 2 && result.m_errors["size"] == "Required");
  const auto rows = resultRows(Json::parse(R"({"max_temperature":923.158,"surfaces":[{"name":"xmin","area":1.0}],"ok":true})"));
  CHECK(rows.size() == 3 && rows[0].m_value == "923.158" && rows[1].m_label == "xmin" && rows[2].m_value == "yes");
}

// Every menu command must exist in the solver, and every solver tool must be reachable from a menu.
static void testMenusMatchTheSolver() {
  std::ifstream file(FEM3D_API_JSON);
  std::set<std::string> tools, used;
  const Json api = Json::parse(file);
  for (const Json& f : api["functions"]) tools.insert(f["name"].get<std::string>());
  std::vector<std::string> labels;
  for (const Menu& menu : menus()) {
    labels.push_back(menu.m_label);
    for (const CommandGroup& group : menu.m_groups)
      for (const Command& command : group.m_commands)
        if (command.m_kind == CommandKind::Tool) used.insert(command.m_target);
  }
  CHECK(tools == used);
  CHECK((labels == std::vector<std::string>{"File", "Settings", "Geometry", "Meshing", "Thermal Analysis", "Structural Analysis", "Distortion Compensation"}));
}

// The unpacked zip must use its own solver and Python, wherever it is; a developer's build uses the source folder.
static void testProjectRoot() {
  namespace fs = std::filesystem;
  const fs::path folder = fs::temp_directory_path() / "fem3d root test";
  const auto addFile = [](const fs::path& path, const char* text = "") {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << text;
  };
  fs::remove_all(folder);
  addFile(folder / "zip/ThermalSolver/python/server.py");
  addFile(folder / "zip/python/python.exe");
  addFile(folder / "source/ThermalSolver/python/server.py");
  addFile(folder / "source/FEM3D-build/CMakeCache.txt", "_Python_EXECUTABLE:INTERNAL=C:/py/python.exe\n");
  const std::string zip = (folder / "zip").generic_u8string(), source = (folder / "source").generic_u8string();
  const std::string gone = (folder / "gone").generic_u8string();
  CHECK(findProjectRoot("", zip + "/bin") == zip);
  CHECK(findProjectRoot(gone, zip + "/bin") == zip);                  // the stored folder was deleted
  CHECK(findProjectRoot(source, zip + "/bin") == source);             // chosen in the settings
  CHECK(findProjectRoot("", source + "/FEM3D-build/QtGui/Release") == source);
  CHECK(findProjectRoot(gone, folder.generic_u8string()) == gone);
  CHECK(solverServer(zip).m_program == zip + "/python/python.exe");
  CHECK(solverServer(zip, "C:/mine/python.exe").m_program == "C:/mine/python.exe");
  CHECK(solverServer(source).m_program == "C:/py/python.exe");
  fs::remove_all(folder);
}

int main() {
  testTools();
  testProgressAndCancel();
  testCancelThatHangs();
  testCrash();
  testStopWhileConnecting();
  testChat();
  testForm();
  testMenusMatchTheSolver();
  testProjectRoot();
  std::cout << (failures ? "FAILED\n" : "all core tests passed\n");
  return failures != 0;
}
