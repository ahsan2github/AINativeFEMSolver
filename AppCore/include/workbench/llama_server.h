#pragma once
// Runs llama.cpp's llama-server as a child process with a chosen GGUF file.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ports.h"

namespace workbench {

// Where an OpenAI-compatible server answers, and how it should.
struct ChatEndpoint {
  std::string m_baseUrl;       // http://127.0.0.1:1234
  std::string m_apiKey;
  bool m_thinking = true;      // let a reasoning model think
  double m_temperature = 0.2;
  int m_maxTokens = 4096;
};

struct LlamaOptions {
  std::string m_serverPath;
  std::string m_modelPath;
  int m_contextSize = 32768;
  int m_gpuLayers = -1;        // -1: llama.cpp decides
  bool m_thinking = true;
};

class LlamaServer {
public:
  enum class State { Stopped, Loading, Ready, Failed };

  explicit LlamaServer(IPlatform& platform) : m_platform(platform) {}
  ~LlamaServer();

  std::function<void()> m_onStateChanged;

  void start(const LlamaOptions& options);
  void stop();
  State state() const { return m_state; }
  const std::string& message() const { return m_message; }
  const ChatEndpoint& endpoint() const { return m_endpoint; }

private:
  void poll(int triesLeft);
  void setState(State state, std::string message);
  void end();

  IPlatform& m_platform;
  std::unique_ptr<IProcess> m_process;
  std::unique_ptr<IHttpCall> m_probe;
  std::shared_ptr<int> m_alive;
  State m_state = State::Stopped;
  std::string m_message;
  std::string m_lastError;
  ChatEndpoint m_endpoint;
};

struct ModelFile {
  std::string m_name;
  std::string m_path;
  unsigned long long m_bytes = 0;
};

// Finds GGUF chat models and llama-server programs that are already on this computer (LM Studio, Jan).
std::vector<ModelFile> findModels(const std::string& home, const std::string& extraFolder = {});
std::vector<std::string> findLlamaServers(const std::string& home);     // best first
// Folders the program needs on PATH to start (LM Studio keeps the CUDA libraries apart from the program).
std::vector<std::string> libraryFolders(const std::string& serverPath);

}  // namespace workbench
