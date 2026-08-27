#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

class GitHubTransport {
 public:
  enum class Method { Get, Post, Patch, Delete };
  enum class Error { None, InvalidRequest, Cancelled, Connection, ResponseTooLarge, IncompleteResponse, OutOfMemory };

  struct Request {
    Method method = Method::Get;
    std::string url;
    std::string bearerToken;
    std::string body;
    const char* contentType = "application/vnd.github+json";
    const char* accept = "application/vnd.github+json";
    size_t maximumResponseBytes = 32 * 1024;
    uint32_t timeoutMs = 20000;
    const std::atomic<bool>* cancelled = nullptr;
  };

  struct Response {
    Error error = Error::None;
    int status = 0;
    std::string body;

    bool transportOk() const { return error == Error::None; }
    bool successful() const { return transportOk() && status >= 200 && status < 300; }
  };

  virtual ~GitHubTransport() = default;
  virtual Response perform(const Request& request) = 0;
  static const char* methodName(Method method);
};

class GitHubHttpTransport final : public GitHubTransport {
 public:
  Response perform(const Request& request) override;
};
