#include "GitHubHttpTransport.h"

#include <Logging.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>

#include <algorithm>

#include "GitHubHttpPolicy.h"

namespace {
constexpr char MODULE[] = "GHHTTP";
constexpr int RECEIVE_BUFFER_BYTES = 2048;
constexpr int TRANSMIT_BUFFER_BYTES = 2048;

struct StringWiper {
  std::string& value;
  ~StringWiper() {
    if (!value.empty()) std::fill(value.begin(), value.end(), '\0');
    value.clear();
  }
};

esp_http_client_method_t idfMethod(const GitHubTransport::Method method) {
  switch (method) {
    case GitHubTransport::Method::Get:
      return HTTP_METHOD_GET;
    case GitHubTransport::Method::Post:
      return HTTP_METHOD_POST;
    case GitHubTransport::Method::Patch:
      return HTTP_METHOD_PATCH;
    case GitHubTransport::Method::Delete:
      return HTTP_METHOD_DELETE;
  }
  return HTTP_METHOD_GET;
}
}  // namespace

const char* GitHubTransport::methodName(const Method method) {
  switch (method) {
    case Method::Get:
      return "GET";
    case Method::Post:
      return "POST";
    case Method::Patch:
      return "PATCH";
    case Method::Delete:
      return "DELETE";
  }
  return "?";
}

GitHubTransport::Response GitHubHttpTransport::perform(const Request& request) {
  Response response;
  const GitHubHttpPolicy::Origin origin = GitHubHttpPolicy::originForUrl(request.url);
  if (origin == GitHubHttpPolicy::Origin::Invalid || request.maximumResponseBytes == 0 || request.timeoutMs == 0 ||
      (!request.bearerToken.empty() && !GitHubHttpPolicy::maySendAuthorization(request.url))) {
    response.error = Error::InvalidRequest;
    return response;
  }
  if (request.cancelled && request.cancelled->load(std::memory_order_relaxed)) {
    response.error = Error::Cancelled;
    return response;
  }

  esp_http_client_config_t config = {};
  config.url = request.url.c_str();
  config.timeout_ms = request.timeoutMs;
  config.buffer_size = RECEIVE_BUFFER_BYTES;
  config.buffer_size_tx = TRANSMIT_BUFFER_BYTES;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.skip_cert_common_name_check = false;
  config.keep_alive_enable = true;
  config.disable_auto_redirect = true;

  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (!client) {
    response.error = Error::OutOfMemory;
    return response;
  }
  esp_http_client_set_method(client, idfMethod(request.method));
  esp_http_client_set_header(client, "User-Agent", "Xteink-Writer/" CROSSPOINT_VERSION);
  esp_http_client_set_header(client, "Accept", request.accept);
  if (origin == GitHubHttpPolicy::Origin::Api) {
    esp_http_client_set_header(client, "X-GitHub-Api-Version", "2026-03-10");
  }
  if (!request.body.empty()) esp_http_client_set_header(client, "Content-Type", request.contentType);
  std::string authorization;
  StringWiper authorizationWiper{authorization};
  if (!request.bearerToken.empty()) {
    authorization = "Bearer " + request.bearerToken;
    esp_http_client_set_header(client, "Authorization", authorization.c_str());
  }

  const esp_err_t opened = esp_http_client_open(client, request.body.size());
  if (opened != ESP_OK) {
    // Deliberately do not log the URL or any response body. The origin and
    // method are sufficient diagnostics and cannot contain credentials.
    LOG_ERR(MODULE, "%s connection to GitHub failed (%d)", methodName(request.method), opened);
    esp_http_client_cleanup(client);
    response.error = Error::Connection;
    return response;
  }
  size_t written = 0;
  while (written < request.body.size()) {
    if (request.cancelled && request.cancelled->load(std::memory_order_relaxed)) {
      esp_http_client_cleanup(client);
      response.error = Error::Cancelled;
      return response;
    }
    const int count = esp_http_client_write(client, request.body.data() + written, request.body.size() - written);
    if (count <= 0) {
      esp_http_client_cleanup(client);
      response.error = Error::Connection;
      return response;
    }
    written += static_cast<size_t>(count);
  }

  const int64_t declaredLength = esp_http_client_fetch_headers(client);
  response.status = esp_http_client_get_status_code(client);
  if (declaredLength > static_cast<int64_t>(request.maximumResponseBytes)) {
    esp_http_client_cleanup(client);
    response.error = Error::ResponseTooLarge;
    return response;
  }
  response.body.reserve(declaredLength > 0 ? static_cast<size_t>(declaredLength) : 512);
  char buffer[RECEIVE_BUFFER_BYTES];
  while (true) {
    if (request.cancelled && request.cancelled->load(std::memory_order_relaxed)) {
      esp_http_client_cleanup(client);
      response.error = Error::Cancelled;
      return response;
    }
    const int count = esp_http_client_read(client, buffer, sizeof(buffer));
    if (count < 0) {
      esp_http_client_cleanup(client);
      response.error = Error::Connection;
      return response;
    }
    if (count == 0) break;
    if (response.body.size() + static_cast<size_t>(count) > request.maximumResponseBytes) {
      esp_http_client_cleanup(client);
      response.error = Error::ResponseTooLarge;
      response.body.clear();
      return response;
    }
    response.body.append(buffer, static_cast<size_t>(count));
  }
  const bool complete = esp_http_client_is_complete_data_received(client);
  esp_http_client_cleanup(client);
  if (!complete && response.status != 204) {
    response.error = Error::IncompleteResponse;
    response.body.clear();
  }
  return response;
}
