#pragma once
// Runs llama.cpp's llama-server as a child process with a chosen GGUF file.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "chat_client.h"
#include "ports.h"

namespace workbench {

struct LlamaOptions {
  std::string serverPath;
  std::string modelPath;
  int contextSize = 32768;
  int gpuLayers = -1;          // -1: llama.cpp decides
  bool thinking = true;
};

class LlamaServer {
public:
  enum class State { Stopped, Loading, Ready, Failed };

  explicit LlamaServer(IPlatform& platform) : platform_(platform) {}
  ~LlamaServer();

  std::function<void()> onStateChanged;

  void start(const LlamaOptions& options);
  void stop();
  State state() const { return state_; }
  const std::string& message() const { return message_; }
  const ChatEndpoint& endpoint() const { return endpoint_; }

private:
  void poll(int triesLeft);
  void setState(State state, std::string message);
  void end();

  IPlatform& platform_;
  std::unique_ptr<IProcess> process_;
  std::unique_ptr<IHttpCall> probe_;
  std::shared_ptr<int> alive_;
  State state_ = State::Stopped;
  std::string message_;
  std::string lastError_;
  ChatEndpoint endpoint_;
};

struct ModelFile {
  std::string name;
  std::string path;
  unsigned long long bytes = 0;
};

// Finds GGUF chat models and llama-server programs that are already on this computer (LM Studio, Jan).
std::vector<ModelFile> findModels(const std::string& home, const std::string& extraFolder = {});
std::vector<std::string> findLlamaServers(const std::string& home);     // best first
// Folders the program needs on PATH to start (LM Studio keeps the CUDA libraries apart from the program).
std::vector<std::string> libraryFolders(const std::string& serverPath);

}  // namespace workbench
