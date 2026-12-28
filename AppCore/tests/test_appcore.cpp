// Tests of the core with a fake platform: no Qt, no processes, no network.
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

#include "workbench/agent.h"
#include "workbench/commands.h"
#include "workbench/form.h"
#include "workbench/llama_server.h"

using namespace workbench;

static int failures = 0;
#define CHECK(x) \
  do { if (!(x)) { ++failures; std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; } } while (0)

struct FakePlatform : IPlatform {
  // Answers like the solver's MCP server: one model, a bar with the surfaces left and right.
  struct Server : IProcess {
    FakePlatform& m_platform;
    explicit Server(FakePlatform& platform) : m_platform(platform) {}
    void start(const ProcessSpec&) override { ++m_platform.m_starts; }
    void stop() override { m_platform.m_server = nullptr; }
    void writeLine(const std::string& line) override {
      const Json message = Json::parse(line);
      m_platform.m_sent.push_back(message);
      if (!message.contains("id")) return;
      const Json body = m_platform.answer(message["method"], message["params"]);
      if (body.is_null()) return;
      Json reply = {{"jsonrpc", "2.0"}, {"id", message["id"]}};
      reply.update(body);
      m_platform.m_tasks.push_back([&platform = m_platform, text = reply.dump()] { if (platform.m_server) platform.m_server->m_onOutputLine(text); });
    }
  };
  struct Call : IHttpCall {
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    ~Call() override { *m_alive = false; }
  };

  Server* m_server = nullptr;
  int m_starts = 0;
  bool m_legacy = false;
  bool m_holdTools = false;
  bool m_hasGrid = false;
  bool m_exports = false;                        // the server has export_geometry
  int m_revision = 0;
  std::vector<Json> m_sent;
  std::deque<std::function<void()>> m_tasks;
  std::deque<std::string> m_replies;             // bodies of the coming chat completions
  std::vector<Json> m_chats;                     // request bodies

  Json answer(const std::string& method, const Json& params) {
    if (method == "server/discover")
      return m_legacy ? Json{{"error", {{"code", -32601}, {"message", "?"}}}} : Json{{"result", {{"instructions", "SI units."}}}};
    if (method == "initialize") return {{"result", {{"instructions", "SI units."}}}};
    if (method == "tools/list" && m_exports)
      return Json::parse(R"({"result":{"tools":[{"name":"new_model","description":"","inputSchema":{}},
        {"name":"grid","description":"","inputSchema":{}},{"name":"export_geometry","description":"","inputSchema":{}}]}})");
    if (method == "tools/list")
      return Json::parse(R"({"result":{"tools":[
        {"name":"new_model","description":"","inputSchema":{"type":"object","properties":{}}},
        {"name":"grid","description":"","inputSchema":{"type":"object","properties":{"model_id":{"type":"string"},"size":{"type":"number"}},"required":["model_id","size"]}},
        {"name":"describe_model","description":"","inputSchema":{"type":"object","properties":{"model_id":{"type":"string"}}},"annotations":{"readOnlyHint":true}},
        {"name":"fix","description":"","inputSchema":{"type":"object","properties":{"model_id":{"type":"string"},"surface":{"type":"string"}},"required":["model_id","surface"],"oneOf":[]}}]}})");
    if (m_holdTools) return nullptr;
    const std::string tool = params["name"];
    const auto ok = [](Json data) { return Json{{"result", {{"content", Json::array()}, {"structuredContent", data}}}}; };
    if (tool == "new_model") return ok({{"model_id", "m1"}});
    if (params["arguments"].value("model_id", "") != "m1") return {{"error", {{"message", "no model_id"}}}};
    if (tool == "grid") m_hasGrid = true, ++m_revision;
    if (tool == "export_geometry")
      return ok(params["arguments"]["known_revision"] == m_revision ? Json{{"revision", m_revision}}
                : Json{{"revision", m_revision}, {"path", "part_" + std::to_string(m_revision) + ".brep"}});
    if (tool == "describe_model" && !m_hasGrid)
      return {{"result", {{"isError", true}, {"content", {{{"type", "text"}, {"text", "call grid first"}}}}}}};
    return ok({{"surfaces", {{{"name", "xmin"}, {"aliases", {"left"}}}, {{"name", "xmax"}, {"aliases", {"right"}}}}}});
  }

  std::unique_ptr<IProcess> createProcess() override {
    auto started = std::make_unique<Server>(*this);
    m_server = started.get();
    return started;
  }
  std::unique_ptr<IHttpCall> send(const HttpRequest& request, HttpHandlers handlers) override {
    auto call = std::make_unique<Call>();
    m_chats.push_back(Json::parse(request.m_body));
    if (m_replies.empty()) return call;          // never answers
    const std::string body = m_replies.front();
    m_replies.pop_front();
    m_tasks.push_back([handlers, body, alive = call->m_alive] {
      for (std::size_t i = 0; i < body.size() && *alive; i += 7) handlers.m_onData(body.substr(i, 7));  // cut anywhere
      if (*alive) handlers.m_onDone(200, "");
    });
    return call;
  }
  void runLater(int ms, std::function<void()> task) override { if (ms == 0) m_tasks.push_back(std::move(task)); }
  int freeTcpPort() override { return 1; }
  void run() {
    while (!m_tasks.empty()) {
      auto task = std::move(m_tasks.front());
      m_tasks.pop_front();
      task();
    }
  }
};

static std::string event(const Json& delta, const char* finish = nullptr) {
  Json choice = {{"delta", delta}, {"finish_reason", nullptr}};
  if (finish) choice["finish_reason"] = finish;
  return "data: " + Json{{"choices", {choice}}}.dump() + "\n\n";
}
static std::string callEvent(const char* name, const std::string& first, const std::string& second) {
  return event({{"tool_calls", {{{"index", 0}, {"id", "c1"}, {"function", {{"name", name}, {"arguments", first}}}}}}}) +
         event({{"tool_calls", {{{"index", 0}, {"function", {{"arguments", second}}}}}}}) + event(Json::object(), "tool_calls") +
         "data: [DONE]\n\n";
}

static void testSolverService(bool legacy) {
  FakePlatform platform;
  platform.m_legacy = legacy;
  SolverService solver(platform);
  solver.start({});
  platform.run();
  CHECK(solver.state() == SolverService::State::Ready);
  CHECK(solver.modelMessage() == "call grid first");
  CHECK(solver.tools().size() == 3);                                           // new_model is hidden
  CHECK(!solver.tool("fix").m_inputSchema["properties"].contains("model_id"));
  CHECK(solver.tool("fix").m_inputSchema["required"] == Json({"surface"}));
  bool done = false;
  solver.run("grid", {{"size", 1}}, Origin::User, [&](const ToolResult& result) {
    done = result.m_ok;
    CHECK(solver.model().is_object());                                         // already refreshed
  });
  CHECK(solver.busy());
  platform.run();
  CHECK(done && !solver.busy());
  CHECK(solver.tool("fix").m_inputSchema["properties"]["surface"]["enum"] == Json({"xmin", "left", "xmax", "right"}));
  CHECK(!solver.activities().back().m_arguments.contains("model_id"));
  CHECK(platform.m_sent.back()["params"].contains("_meta") == !legacy);

  // The server dies during a call: the caller still gets its one answer.
  platform.m_holdTools = true;
  int answers = 0;
  solver.run("grid", {{"size", 1}}, Origin::User, [&](const ToolResult& result) { answers += !result.m_ok; });
  platform.m_server->m_onExit("crashed");
  platform.run();
  CHECK(answers == 1);
  CHECK(!solver.busy());
  CHECK(solver.state() == SolverService::State::Failed && solver.message() == "crashed");
}

static void testStopWhileConnecting() {
  FakePlatform platform;
  SolverService solver(platform);
  solver.start({});
  solver.stop();
  platform.run();
  CHECK(solver.state() == SolverService::State::Stopped);
}

static void testGeometryFollowsTheModel() {
  FakePlatform platform;
  platform.m_exports = true;
  SolverService solver(platform);
  int changes = 0;
  solver.m_onGeometryChanged = [&] { ++changes; };
  solver.start({});
  platform.run();
  CHECK(solver.tools().size() == 1);                                           // not offered to the user or the assistant
  solver.run("grid", Json::object(), Origin::User);
  platform.run();
  CHECK(changes == 1 && solver.geometryFile() == "part_1.brep");
  for (int i = 0; i < 3; ++i) solver.run("grid", Json::object(), Origin::User);
  platform.run();
  CHECK(solver.geometryFile() == "part_4.brep");                               // the last change always arrives
  CHECK(solver.activities().size() == 4);                                      // and exports are not listed as actions
  solver.start({});
  CHECK(solver.geometryFile().empty());
}

static void testAgent() {
  FakePlatform platform;
  SolverService solver(platform);
  solver.start({});
  platform.run();
  solver.run("grid", {{"size", 2}}, Origin::User);
  platform.run();

  Agent agent(platform, solver);
  std::string text, error = "unset", tool;
  agent.m_onText = [&](const std::string& piece) { text += piece; };
  agent.m_onFinished = [&](const std::string& message) { error = message; };
  agent.m_onToolFinished = [&](const std::string& name, const ToolResult& result) { tool = name + (result.m_ok ? " ok" : " failed"); };
  platform.m_replies = {event({{"reasoning_content", "hm"}}) + callEvent("fix", "{\"surface\":", "\"left\"}"),
               event({{"content", "300 K"}}) + event(Json::object(), "stop") + "data: [DONE]\n\n"};
  agent.send({}, "solve it");
  platform.run();
  CHECK(text == "300 K" && error.empty() && tool == "fix ok" && !agent.running());
  CHECK(platform.m_chats.size() == 2);
  const Json& messages = platform.m_chats[1]["messages"];
  CHECK(messages.size() == 4 && messages[0]["role"] == "system" && messages[3]["role"] == "tool" && messages[3]["tool_call_id"] == "c1");
  CHECK(messages[1]["content"].get<std::string>().find("- grid {\"size\":2}") != std::string::npos);   // the GUI action
  CHECK(platform.m_chats[0]["tools"][2]["function"]["parameters"]["properties"]["surface"]["description"].get<std::string>()
            .find("xmin (also left)") != std::string::npos);
  CHECK(!platform.m_chats[0]["tools"][2]["function"]["parameters"].contains("oneOf"));

  // Broken arguments go back to the model as an error, and the history stays valid JSON.
  platform.m_replies = {callEvent("fix", "{\"surf", ""), event({{"content", "sorry"}}, "stop")};
  agent.send({}, "again");
  platform.run();
  CHECK(tool == "fix failed");
  CHECK(platform.m_chats.back()["messages"].dump().find("\"arguments\":\"{}\"") != std::string::npos);

  // Stop during a tool call: every call has a reply, and the late result changes nothing.
  platform.m_holdTools = true;
  platform.m_replies = {callEvent("fix", "{\"surface\":\"left\"}", "")};
  agent.send({}, "once more");
  platform.run();
  CHECK(agent.running());
  agent.stop();
  CHECK(!agent.running() && error.empty());
  CHECK(agent.messages().back()["role"] == "tool");
  const auto size = agent.messages().size();
  platform.m_server->m_onExit("gone");
  platform.run();
  CHECK(agent.messages().size() == size);
}

static void testForm() {
  ToolDefinition tool;
  tool.m_inputSchema = Json::parse(R"({"properties":{"size":{"type":"array","minItems":3,"maxItems":3},"voxel_size":{"type":"number"},
    "n":{"type":"integer","default":1},"quadratic":{"type":"boolean","default":true},"axis":{"type":"string","enum":["x","y"]}},
    "required":["size","voxel_size"]})");
  const auto fields = formFields(tool);
  CHECK(fields.size() == 5 && fields[0].m_count == 3 && fields[1].m_label == "Voxel size" && fields[2].m_defaultText == "1");
  CHECK(fields[3].m_kind == FieldKind::Boolean && fields[3].m_defaultText == "true" && fields[4].m_choices.size() == 2);
  auto result = readForm(fields, {{"size", "[0.1, 0.02 ,1e-2]"}, {"voxel_size", " 5e-3 "}, {"n", "2"}, {"quadratic", "false"}});
  CHECK(result.ok() && result.m_arguments.dump() == R"({"size":[0.1,0.02,0.01],"voxel_size":0.005,"n":2,"quadratic":false})");
  result = readForm(fields, {{"size", "1,2"}, {"voxel_size", "5mm"}, {"n", "1.5"}});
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
  CHECK((labels == std::vector<std::string>{"Settings", "Geometry", "Meshing", "Thermal Analysis", "Structural Analysis", "Distortion Compensation"}));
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
  addFile(folder / "zip/ThermalSolver/python/mcp_server.py");
  addFile(folder / "zip/python/python.exe");
  addFile(folder / "source/ThermalSolver/python/mcp_server.py");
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
  testSolverService(false);
  testSolverService(true);
  testStopWhileConnecting();
  testGeometryFollowsTheModel();
  testAgent();
  testForm();
  testMenusMatchTheSolver();
  testProjectRoot();
  std::cout << (failures ? "FAILED\n" : "all core tests passed\n");
  return failures != 0;
}
