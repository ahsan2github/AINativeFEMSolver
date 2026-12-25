#pragma once
// Ports: what the application core needs from the outside world. The core only sees these interfaces; the GUI
// (or a test) supplies the implementations. Nothing in AppCore may include a Qt header.
//
// Threading rule: the core is single-threaded and never blocks. Every callback arrives on the thread that
// called the core, and never from inside the call that registered it.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace workbench {

struct ProcessSpec {
  std::string program;
  std::vector<std::string> arguments;
  std::string workingDirectory;
  std::vector<std::string> extraPath;             // folders put in front of PATH, for the child's DLLs
};

// A child process that talks in lines of UTF-8 text. Destroying it ends the process.
class IProcess {
public:
  virtual ~IProcess() = default;
  std::function<void(const std::string&)> onOutputLine;
  std::function<void(const std::string&)> onErrorLine;
  std::function<void(const std::string& reason)> onExit;   // also when it could not be started
  virtual void start(const ProcessSpec& spec) = 0;
  virtual void writeLine(const std::string& line) = 0;
  virtual void stop() = 0;                        // closes stdin, then kills if needed; onExit is not called
};

struct HttpRequest {
  std::string method = "GET";
  std::string url;
  std::map<std::string, std::string> headers;
  std::string body;
};

struct HttpHandlers {
  std::function<void(const std::string& bytes)> onData;              // body, as it arrives
  std::function<void(int status, const std::string& error)> onDone;  // exactly once; status 0: no connection
};

// A request in flight. Destroying it aborts the request, and no handler is called any more.
class IHttpCall {
public:
  virtual ~IHttpCall() = default;
};

class IPlatform {
public:
  virtual ~IPlatform() = default;
  virtual std::unique_ptr<IProcess> createProcess() = 0;
  virtual std::unique_ptr<IHttpCall> send(const HttpRequest& request, HttpHandlers handlers) = 0;
  virtual void runLater(int milliseconds, std::function<void()> task) = 0;
  virtual int freeTcpPort() = 0;
};

}  // namespace workbench
