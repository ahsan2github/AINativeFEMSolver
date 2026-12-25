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
    FakePlatform& p;
    explicit Server(FakePlatform& platform) : p(platform) {}
    void start(const ProcessSpec&) override { ++p.starts; }
    void stop() override { p.server = nullptr; }
    void writeLine(const std::string& line) override {
      const Json m = Json::parse(line);
      p.sent.push_back(m);
      if (!m.contains("id")) return;
      const Json body = p.answer(m["method"], m["params"]);
      if (body.is_null()) return;
      Json reply = {{"jsonrpc", "2.0"}, {"id", m["id"]}};
      reply.update(body);
      p.tasks.push_back([&platform = p, text = reply.dump()] { if (platform.server) platform.server->onOutputLine(text); });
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
    const auto ok = [](Json d) { return Json{{"result", {{"content", Json::array()}, {"structuredContent", d}}}}; };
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
    auto s = std::make_unique<Server>(*this);
    server = s.get();
    return s;
  }
  std::unique_ptr<IHttpCall> send(const HttpRequest& r, HttpHandlers h) override {
    auto call = std::make_unique<Call>();
    chats.push_back(Json::parse(r.body));
    if (replies.empty()) return call;            // never answers
    const std::string body = replies.front();
    replies.pop_front();
    tasks.push_back([h, body, alive = call->alive] {
      for (std::size_t i = 0; i < body.size() && *alive; i += 7) h.onData(body.substr(i, 7));   // cut anywhere
      if (*alive) h.onDone(200, "");
    });
    return call;
  }
  void runLater(int ms, std::function<void()> t) override { if (ms == 0) tasks.push_back(std::move(t)); }
  int freeTcpPort() override { return 1; }
  void run() {
    while (!tasks.empty()) {
      auto t = std::move(tasks.front());
      tasks.pop_front();
      t();
    }
  }
};

static std::string event(const Json& delta, const char* finish = nullptr) {
  Json choice = {{"delta", delta}, {"finish_reason", nullptr}};
  if (finish) choice["finish_reason"] = finish;
  return "data: " + Json{{"choices", {choice}}}.dump() + "\n\n";
}
static std::string callEvent(const char* name, const std::string& a, const std::string& b) {
  return event({{"tool_calls", {{{"index", 0}, {"id", "c1"}, {"function", {{"name", name}, {"arguments", a}}}}}}}) +
         event({{"tool_calls", {{{"index", 0}, {"function", {{"arguments", b}}}}}}}) + event(Json::object(), "tool_calls") +
         "data: [DONE]\n\n";
}

static void testSolverService(bool legacy) {
  FakePlatform p;
  p.legacy = legacy;
  SolverService s(p);
  s.start({});
  p.run();
  CHECK(s.state() == SolverService::State::Ready);
  CHECK(s.modelMessage() == "call grid first");
  CHECK(s.tools().size() == 3);                                           // new_model is hidden
  CHECK(!s.tool("fix").inputSchema["properties"].contains("model_id"));
  CHECK(s.tool("fix").inputSchema["required"] == Json({"surface"}));
  bool done = false;
  s.run("grid", {{"size", 1}}, Origin::User, [&](const ToolResult& r) {
    done = r.ok;
    CHECK(s.model().is_object());                                         // already refreshed
  });
  CHECK(s.busy());
  p.run();
  CHECK(done && !s.busy());
  CHECK(s.tool("fix").inputSchema["properties"]["surface"]["enum"] == Json({"xmin", "left", "xmax", "right"}));
  CHECK(!s.activities().back().arguments.contains("model_id"));
  CHECK(p.sent.back()["params"].contains("_meta") == !legacy);

  // The server dies during a call: the caller still gets its one answer.
  p.holdTools = true;
  int answers = 0;
  s.run("grid", {{"size", 1}}, Origin::User, [&](const ToolResult& r) { answers += !r.ok; });
  p.server->onExit("crashed");
  p.run();
  CHECK(answers == 1);
  CHECK(!s.busy());
  CHECK(s.state() == SolverService::State::Failed && s.message() == "crashed");
}

static void testStopWhileConnecting() {
  FakePlatform p;
  SolverService s(p);
  s.start({});
  s.stop();
  p.run();
  CHECK(s.state() == SolverService::State::Stopped);
}

static void testGeometryFollowsTheModel() {
  FakePlatform p;
  p.exports = true;
  SolverService s(p);
  int changes = 0;
  s.onGeometryChanged = [&] { ++changes; };
  s.start({});
  p.run();
  CHECK(s.tools().size() == 1);                                           // not offered to the user or the assistant
  s.run("grid", Json::object(), Origin::User);
  p.run();
  CHECK(changes == 1 && s.geometryFile() == "part_1.brep");
  for (int i = 0; i < 3; ++i) s.run("grid", Json::object(), Origin::User);
  p.run();
  CHECK(s.geometryFile() == "part_4.brep");                               // the last change always arrives
  CHECK(s.activities().size() == 4);                                      // and exports are not listed as actions
  s.start({});
  CHECK(s.geometryFile().empty());
}

static void testAgent() {
  FakePlatform p;
  SolverService s(p);
  s.start({});
  p.run();
  s.run("grid", {{"size", 2}}, Origin::User);
  p.run();

  Agent a(p, s);
  std::string text, error = "unset", tool;
  a.onText = [&](const std::string& t) { text += t; };
  a.onFinished = [&](const std::string& e) { error = e; };
  a.onToolFinished = [&](const std::string& n, const ToolResult& r) { tool = n + (r.ok ? " ok" : " failed"); };
  p.replies = {event({{"reasoning_content", "hm"}}) + callEvent("fix", "{\"surface\":", "\"left\"}"),
               event({{"content", "300 K"}}) + event(Json::object(), "stop") + "data: [DONE]\n\n"};
  a.send({}, "solve it");
  p.run();
  CHECK(text == "300 K" && error.empty() && tool == "fix ok" && !a.running());
  CHECK(p.chats.size() == 2);
  const Json& m = p.chats[1]["messages"];
  CHECK(m.size() == 4 && m[0]["role"] == "system" && m[3]["role"] == "tool" && m[3]["tool_call_id"] == "c1");
  CHECK(m[1]["content"].get<std::string>().find("- grid {\"size\":2}") != std::string::npos);   // the GUI action
  CHECK(p.chats[0]["tools"][2]["function"]["parameters"]["properties"]["surface"]["description"].get<std::string>()
            .find("xmin (also left)") != std::string::npos);
  CHECK(!p.chats[0]["tools"][2]["function"]["parameters"].contains("oneOf"));

  // Broken arguments go back to the model as an error, and the history stays valid JSON.
  p.replies = {callEvent("fix", "{\"surf", ""), event({{"content", "sorry"}}, "stop")};
  a.send({}, "again");
  p.run();
  CHECK(tool == "fix failed");
  CHECK(p.chats.back()["messages"].dump().find("\"arguments\":\"{}\"") != std::string::npos);

  // Stop during a tool call: every call has a reply, and the late result changes nothing.
  p.holdTools = true;
  p.replies = {callEvent("fix", "{\"surface\":\"left\"}", "")};
  a.send({}, "once more");
  p.run();
  CHECK(a.running());
  a.stop();
  CHECK(!a.running() && error.empty());
  CHECK(a.messages().back()["role"] == "tool");
  const auto size = a.messages().size();
  p.server->onExit("gone");
  p.run();
  CHECK(a.messages().size() == size);
}

static void testForm() {
  ToolDefinition t;
  t.inputSchema = Json::parse(R"({"properties":{"size":{"type":"array","minItems":3,"maxItems":3},"voxel_size":{"type":"number"},
    "n":{"type":"integer","default":1},"quadratic":{"type":"boolean","default":true},"axis":{"type":"string","enum":["x","y"]}},
    "required":["size","voxel_size"]})");
  const auto fields = formFields(t);
  CHECK(fields.size() == 5 && fields[0].count == 3 && fields[1].label == "Voxel size" && fields[2].defaultText == "1");
  CHECK(fields[3].kind == FieldKind::Boolean && fields[3].defaultText == "true" && fields[4].choices.size() == 2);
  auto r = readForm(fields, {{"size", "[0.1, 0.02 ,1e-2]"}, {"voxel_size", " 5e-3 "}, {"n", "2"}, {"quadratic", "false"}});
  CHECK(r.ok() && r.arguments.dump() == R"({"size":[0.1,0.02,0.01],"voxel_size":0.005,"n":2,"quadratic":false})");
  r = readForm(fields, {{"size", "1,2"}, {"voxel_size", "5mm"}, {"n", "1.5"}});
  CHECK(r.errors.size() == 3);
  r = readForm(fields, {});
  CHECK(r.errors.size() == 2 && r.errors["size"] == "Required");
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
  for (const Menu& m : menus()) {
    labels.push_back(m.label);
    for (const CommandGroup& g : m.groups)
      for (const Command& c : g.commands)
        if (c.kind == CommandKind::Tool) used.insert(c.target);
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
