#include "workbench/llama_server.h"
#include "workbench/json.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <random>
#include <tuple>
#include <utility>

namespace fs = std::filesystem;

namespace workbench {
namespace {

constexpr int kPollMs = 500;
constexpr int kMaxPolls = 600;        // 5 minutes: large files on a slow disk

std::string randomKey() {
  std::random_device device;
  std::string key;
  for (int i = 0; i < 32; ++i) key += "0123456789abcdef"[device() % 16];
  return key;
}

std::string utf8(const fs::path& path) { return path.generic_u8string(); }

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  return text;
}

void collectModels(const fs::path& folder, std::vector<ModelFile>& out) {
  std::error_code ec;
  fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    std::error_code fileError;
    if (!it->is_regular_file(fileError) || lower(utf8(it->path().extension())) != ".gguf") continue;
    const std::string stem = utf8(it->path().stem());
    const auto bytes = it->file_size(fileError);
    // Not chat models: vision projectors, later parts of a split file, small embedding models.
    if (lower(stem).find("mmproj") != std::string::npos || bytes < 200'000'000ull) continue;
    if (stem.find("-of-") != std::string::npos && stem.find("-00001-of-") == std::string::npos) continue;
    const std::string name = stem == "model" ? utf8(it->path().parent_path().filename()) : stem;   // Jan's layout
    out.push_back({name, utf8(it->path()), bytes});
  }
}

std::vector<int> versionOf(const std::string& name) {
  std::vector<int> version;
  int value = -1;
  for (const char letter : name.substr(name.rfind('-') + 1)) {
    if (letter >= '0' && letter <= '9') value = std::max(value, 0) * 10 + (letter - '0');
    else if (value >= 0) { version.push_back(value); value = -1; }
  }
  if (value >= 0) version.push_back(value);
  return version;
}

}  // namespace

LlamaServer::~LlamaServer() {
  m_onStateChanged = nullptr;
  end();
}

void LlamaServer::start(const LlamaOptions& options) {
  end();
  std::error_code ec;
  if (!fs::is_regular_file(fs::u8path(options.m_serverPath), ec))
    return setState(State::Failed, "Choose the llama-server program first.");
  if (!fs::is_regular_file(fs::u8path(options.m_modelPath), ec))
    return setState(State::Failed, "Choose a GGUF model file first.");

  const int port = m_platform.freeTcpPort();
  m_endpoint = {};
  m_endpoint.m_baseUrl = "http://127.0.0.1:" + std::to_string(port);
  m_endpoint.m_apiKey = randomKey();    // other programs on this computer cannot use the model
  m_endpoint.m_thinking = options.m_thinking;

  ProcessSpec spec;
  spec.m_program = options.m_serverPath;
  spec.m_extraPath = libraryFolders(options.m_serverPath);
  spec.m_arguments = {"--model", options.m_modelPath, "--host", "127.0.0.1", "--port", std::to_string(port),
                      "--ctx-size", std::to_string(options.m_contextSize), "--parallel", "1", "--jinja", "--no-webui",
                      "--api-key", m_endpoint.m_apiKey};
  if (options.m_gpuLayers >= 0) {
    spec.m_arguments.push_back("--n-gpu-layers");
    spec.m_arguments.push_back(std::to_string(options.m_gpuLayers));
  }

  m_alive = std::make_shared<int>(0);
  m_lastError.clear();
  m_process = m_platform.createProcess();
  m_process->m_onErrorLine = [this](const std::string& line) {
    if (lower(line).find("error") != std::string::npos) m_lastError = line;
  };
  m_process->m_onExit = [this](const std::string& reason) {
    const std::string text = m_lastError.empty() ? reason : m_lastError;
    end();
    setState(State::Failed, "llama-server stopped: " + text);
  };
  setState(State::Loading, "Loading " + utf8(fs::u8path(options.m_modelPath).filename()) + "...");
  m_process->start(spec);
  poll(kMaxPolls);
}

void LlamaServer::stop() {
  end();
  setState(State::Stopped, {});
}

void LlamaServer::end() {
  m_alive.reset();
  m_probe.reset();
  if (m_process) {
    m_process->stop();
    m_platform.runLater(0, [old = std::shared_ptr<IProcess>(std::move(m_process))] {});
  }
}

void LlamaServer::poll(int triesLeft) {
  m_platform.runLater(kPollMs, [this, triesLeft, alive = std::weak_ptr<int>(m_alive)] {
    if (alive.expired()) return;
    if (triesLeft == 0) {
      end();
      return setState(State::Failed, "The model did not load within 5 minutes.");
    }
    HttpRequest request;
    request.m_url = m_endpoint.m_baseUrl + "/health";
    m_probe = m_platform.send(request, {nullptr, [this, triesLeft](int status, const std::string&) {
      if (status == 200) setState(State::Ready, {});
      else poll(triesLeft - 1);          // 503 while loading, 0 before it listens
    }});
  });
}

void LlamaServer::setState(State state, std::string message) {
  m_state = state;
  m_message = std::move(message);
  if (m_onStateChanged) m_onStateChanged();
}

std::vector<ModelFile> findModels(const std::string& home, const std::string& extraFolder) {
  std::vector<ModelFile> models;
  const fs::path homeFolder = fs::u8path(home);
  collectModels(homeFolder / ".lmstudio/models", models);
  collectModels(homeFolder / "AppData/Roaming/Jan/data/llamacpp/models", models);
  if (!extraFolder.empty()) collectModels(fs::u8path(extraFolder), models);
  std::sort(models.begin(), models.end(), [](const ModelFile& left, const ModelFile& right) {
    return std::make_pair(lower(left.m_name), left.m_path) < std::make_pair(lower(right.m_name), right.m_path);
  });
  models.erase(std::unique(models.begin(), models.end(),
                           [](const ModelFile& left, const ModelFile& right) { return left.m_path == right.m_path; }), models.end());
  return models;
}

std::vector<std::string> findLlamaServers(const std::string& home) {
  struct Candidate { int m_rank; std::vector<int> m_version; std::string m_path; };
  std::vector<Candidate> found;
  std::error_code ec;
  fs::directory_iterator it(fs::u8path(home) / ".lmstudio/extensions/backends", ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    for (const char* program : {"llama-server.exe", "llama-server"}) {
      std::error_code fileError;
      if (!fs::is_regular_file(it->path() / program, fileError)) continue;
      const std::string name = lower(utf8(it->path().filename()));
      const auto has = [&](const char* word) { return name.find(word) != std::string::npos; };
      found.push_back({has("cuda") ? 2 : has("vulkan") ? 1 : 0, versionOf(name), utf8(it->path() / program)});
    }
  }
  std::sort(found.begin(), found.end(), [](const Candidate& left, const Candidate& right) {
    return std::tie(left.m_rank, left.m_version) > std::tie(right.m_rank, right.m_version);
  });
  std::vector<std::string> paths;
  for (Candidate& candidate : found) paths.push_back(std::move(candidate.m_path));
  return paths;
}

std::vector<std::string> libraryFolders(const std::string& serverPath) {
  const fs::path folder = fs::u8path(serverPath).parent_path();
  std::vector<std::string> folders{utf8(folder)};
  std::ifstream file(folder / "backend-manifest.json");
  if (!file) return folders;
  const Json manifest = Json::parse(file, nullptr, false);
  if (!manifest.is_object()) return folders;
  for (const Json& name : manifest.value("vendor_lib_package_names", Json::array()))
    if (name.is_string()) folders.push_back(utf8(folder.parent_path() / "vendor" / name.get<std::string>()));
  return folders;
}

}  // namespace workbench
