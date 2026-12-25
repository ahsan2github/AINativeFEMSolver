// Tests of the core with a fake platform: no Qt, no processes, no network.
#include <deque>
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
    FakePlatform& platform;
    explicit Server(FakePlatform& platform) : platform(platform) {}
    void start(const ProcessSpec&) override { ++platform.starts; }
    void stop() override { platform.server = nullptr; }
    void writeLine(const std::string& line) override {
      const Json message = Json::parse(line);
      platform.sent.push_back(message);
      if (!message.contains("id")) return;
      const Json body = platform.answer(message["method"], message["params"]);
      if (body.is_null()) return;
      Json reply = {{"jsonrpc", "2.0"}, {"id", message["id"]}};
      reply.update(body);
      platform.tasks.push_back([&platform = platform, text = reply.dump()] { if (platform.server) platform.server->onOutputLine(text); });
    }
  };
  struct Call : IHttpCall {
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    ~Call() override { *alive = false; }
  };

  Server* server = nullptr;
  int starts = 0;
  bool legacy = false;
  bool holdTools = false;
  bool hasGrid = false;
  bool exports = false;                          // the server has export_geometry
  int revision = 0;
  std::vector<Json> sent;
  std::deque<std::function<void()>> tasks;
  std::deque<std::string> replies;               // bodies of the coming chat completions
  std::vector<Json> chats;                       // request bodies

  Json answer(const std::string& method, const Json& params) {
    if (method == "server/discover")
      return legacy ? Json{{"error", {{"code", -32601}, {"message", "?"}}}} : Json{{"result", {{"instructions", "SI units."}}}};
    if (method == "initialize") return {{"result", {{"instructions", "SI units."}}}};
    if (method == "tools/list" && exports)
      return Json::parse(R"({"result":{"tools":[{"name":"new_model","description":"","inputSchema":{}},
        {"name":"grid","description":"","inputSchema":{}},{"name":"export_geometry","description":"","inputSchema":{}}]}})");
    if (method == "tools/list")
      return Json::parse(R"({"result":{"tools":[
        {"name":"new_model","description":"","inputSchema":{"type":"object","properties":{}}},
        {"name":"grid","description":"","inputSchema":{"type":"object","properties":{"model_id":{"type":"string"},"size":{"type":"number"}},"required":["model_id","size"]}},
        {"name":"describe_model","description":"","inputSchema":{"type":"object","properties":{"model_id":{"type":"string"}}},"annotations":{"readOnlyHint":true}},
        {"name":"fix","description":"","inputSchema":{"type":"object","properties":{"model_id":{"type":"string"},"surface":{"type":"string"}},"required":["model_id","surface"],"oneOf":[]}}]}})");
    if (holdTools) return nullptr;
    const std::string tool = params["name"];
    const auto ok = [](Json data) { return Json{{"result", {{"content", Json::array()}, {"structuredContent", data}}}}; };
    if (tool == "new_model") return ok({{"model_id", "m1"}});
    if (params["arguments"].value("model_id", "") != "m1") return {{"error", {{"message", "no model_id"}}}};
    if (tool == "grid") hasGrid = true, ++revision;
    if (tool == "export_geometry")
      return ok(params["arguments"]["known_revision"] == revision ? Json{{"revision", revision}}
                : Json{{"revision", revision}, {"path", "part_" + std::to_string(revision) + ".brep"}});
    if (tool == "describe_model" && !hasGrid)
      return {{"result", {{"isError", true}, {"content", {{{"type", "text"}, {"text", "call grid first"}}}}}}};
    return ok({{"surfaces", {{{"name", "xmin"}, {"aliases", {"left"}}}, {{"name", "xmax"}, {"aliases", {"right"}}}}}});
  }

  std::unique_ptr<IProcess> createProcess() override {
    auto started = std::make_unique<Server>(*this);
    server = started.get();
    return started;
  }
  std::unique_ptr<IHttpCall> send(const HttpRequest& request, HttpHandlers handlers) override {
    auto call = std::make_unique<Call>();
    chats.push_back(Json::parse(request.body));
    if (replies.empty()) return call;            // never answers
    const std::string body = replies.front();
    replies.pop_front();
    tasks.push_back([handlers, body, alive = call->alive] {
      for (std::size_t i = 0; i < body.size() && *alive; i += 7) handlers.onData(body.substr(i, 7));   // cut anywhere
      if (*alive) handlers.onDone(200, "");
    });
    return call;
  }
  void runLater(int ms, std::function<void()> task) override { if (ms == 0) tasks.push_back(std::move(task)); }
  int freeTcpPort() override { return 1; }
  void run() {
    while (!tasks.empty()) {
      auto task = std::move(tasks.front());
      tasks.pop_front();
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
  platform.legacy = legacy;
  SolverService solver(platform);
  solver.start({});
  platform.run();
  CHECK(solver.state() == SolverService::State::Ready);
  CHECK(solver.modelMessage() == "call grid first");
  CHECK(solver.tools().size() == 3);                                           // new_model is hidden
  CHECK(!solver.tool("fix").inputSchema["properties"].contains("model_id"));
  CHECK(solver.tool("fix").inputSchema["required"] == Json({"surface"}));
  bool done = false;
  solver.run("grid", {{"size", 1}}, Origin::User, [&](const ToolResult& result) {
    done = result.ok;
    CHECK(solver.model().is_object());                                         // already refreshed
  });
  CHECK(solver.busy());
  platform.run();
  CHECK(done && !solver.busy());
  CHECK(solver.tool("fix").inputSchema["properties"]["surface"]["enum"] == Json({"xmin", "left", "xmax", "right"}));
  CHECK(!solver.activities().back().arguments.contains("model_id"));
  CHECK(platform.sent.back()["params"].contains("_meta") == !legacy);

  // The server dies during a call: the caller still gets its one answer.
  platform.holdTools = true;
  int answers = 0;
  solver.run("grid", {{"size", 1}}, Origin::User, [&](const ToolResult& result) { answers += !result.ok; });
  platform.server->onExit("crashed");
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
  platform.exports = true;
  SolverService solver(platform);
  int changes = 0;
  solver.onGeometryChanged = [&] { ++changes; };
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
  agent.onText = [&](const std::string& piece) { text += piece; };
  agent.onFinished = [&](const std::string& message) { error = message; };
  agent.onToolFinished = [&](const std::string& name, const ToolResult& result) { tool = name + (result.ok ? " ok" : " failed"); };
  platform.replies = {event({{"reasoning_content", "hm"}}) + callEvent("fix", "{\"surface\":", "\"left\"}"),
               event({{"content", "300 K"}}) + event(Json::object(), "stop") + "data: [DONE]\n\n"};
  agent.send({}, "solve it");
  platform.run();
  CHECK(text == "300 K" && error.empty() && tool == "fix ok" && !agent.running());
  CHECK(platform.chats.size() == 2);
  const Json& messages = platform.chats[1]["messages"];
  CHECK(messages.size() == 4 && messages[0]["role"] == "system" && messages[3]["role"] == "tool" && messages[3]["tool_call_id"] == "c1");
  CHECK(messages[1]["content"].get<std::string>().find("- grid {\"size\":2}") != std::string::npos);   // the GUI action
  CHECK(platform.chats[0]["tools"][2]["function"]["parameters"]["properties"]["surface"]["description"].get<std::string>()
            .find("xmin (also left)") != std::string::npos);
  CHECK(!platform.chats[0]["tools"][2]["function"]["parameters"].contains("oneOf"));

  // Broken arguments go back to the model as an error, and the history stays valid JSON.
  platform.replies = {callEvent("fix", "{\"surf", ""), event({{"content", "sorry"}}, "stop")};
  agent.send({}, "again");
  platform.run();
  CHECK(tool == "fix failed");
  CHECK(platform.chats.back()["messages"].dump().find("\"arguments\":\"{}\"") != std::string::npos);

  // Stop during a tool call: every call has a reply, and the late result changes nothing.
  platform.holdTools = true;
  platform.replies = {callEvent("fix", "{\"surface\":\"left\"}", "")};
  agent.send({}, "once more");
  platform.run();
  CHECK(agent.running());
  agent.stop();
  CHECK(!agent.running() && error.empty());
  CHECK(agent.messages().back()["role"] == "tool");
  const auto size = agent.messages().size();
  platform.server->onExit("gone");
  platform.run();
  CHECK(agent.messages().size() == size);
}

static void testForm() {
  ToolDefinition tool;
  tool.inputSchema = Json::parse(R"({"properties":{"size":{"type":"array","minItems":3,"maxItems":3},"voxel_size":{"type":"number"},
    "n":{"type":"integer","default":1},"quadratic":{"type":"boolean","default":true},"axis":{"type":"string","enum":["x","y"]}},
    "required":["size","voxel_size"]})");
  const auto fields = formFields(tool);
  CHECK(fields.size() == 5 && fields[0].count == 3 && fields[1].label == "Voxel size" && fields[2].defaultText == "1");
  CHECK(fields[3].kind == FieldKind::Boolean && fields[3].defaultText == "true" && fields[4].choices.size() == 2);
  auto result = readForm(fields, {{"size", "[0.1, 0.02 ,1e-2]"}, {"voxel_size", " 5e-3 "}, {"n", "2"}, {"quadratic", "false"}});
  CHECK(result.ok() && result.arguments.dump() == R"({"size":[0.1,0.02,0.01],"voxel_size":0.005,"n":2,"quadratic":false})");
  result = readForm(fields, {{"size", "1,2"}, {"voxel_size", "5mm"}, {"n", "1.5"}});
  CHECK(result.errors.size() == 3);
  result = readForm(fields, {});
  CHECK(result.errors.size() == 2 && result.errors["size"] == "Required");
  const auto rows = resultRows(Json::parse(R"({"max_temperature":923.158,"surfaces":[{"name":"xmin","area":1.0}],"ok":true})"));
  CHECK(rows.size() == 3 && rows[0].value == "923.158" && rows[1].label == "xmin" && rows[2].value == "yes");
}

// Every menu command must exist in the solver, and every solver tool must be reachable from a menu.
static void testMenusMatchTheSolver() {
  std::ifstream file(FEM3D_API_JSON);
  std::set<std::string> tools, used;
  const Json api = Json::parse(file);
  for (const Json& f : api["functions"]) tools.insert(f["name"].get<std::string>());
  std::vector<std::string> labels;
  for (const Menu& menu : menus()) {
    labels.push_back(menu.label);
    for (const CommandGroup& group : menu.groups)
      for (const Command& command : group.commands)
        if (command.kind == CommandKind::Tool) used.insert(command.target);
  }
  CHECK(tools == used);
  CHECK((labels == std::vector<std::string>{"Settings", "Geometry", "Meshing", "Thermal Analysis", "Structural Analysis", "Distortion Compensation"}));
}

int main() {
  testSolverService(false);
  testSolverService(true);
  testStopWhileConnecting();
  testGeometryFollowsTheModel();
  testAgent();
  testForm();
  testMenusMatchTheSolver();
  std::cout << (failures ? "FAILED\n" : "all core tests passed\n");
  return failures != 0;
}
