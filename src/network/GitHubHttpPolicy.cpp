#include "GitHubHttpPolicy.h"

#include <cctype>

namespace GitHubHttpPolicy {
namespace {
constexpr char OAUTH_ORIGIN[] = "https://github.com";
constexpr char API_ORIGIN[] = "https://api.github.com";

bool hasUnsafeUrlCharacters(const std::string& url) { return url.find_first_of("\r\n\t#@\\") != std::string::npos; }

bool hasPrefixPath(const std::string& url, const char* origin) {
  const std::string prefix = std::string(origin) + "/";
  return url.starts_with(prefix) && url.size() > prefix.size();
}

std::string encode(const std::string& value, const bool path) {
  static constexpr char HEX[] = "0123456789ABCDEF";
  std::string result;
  result.reserve(value.size() * 3);
  for (const unsigned char byte : value) {
    const bool unreserved = std::isalnum(byte) || byte == '-' || byte == '_' || byte == '.' || byte == '~';
    if (unreserved) {
      result.push_back(static_cast<char>(byte));
    } else if (!path && byte == ' ') {
      result.push_back('+');
    } else {
      result.push_back('%');
      result.push_back(HEX[byte >> 4]);
      result.push_back(HEX[byte & 0x0F]);
    }
  }
  return result;
}
}  // namespace

Origin originForUrl(const std::string& url) {
  if (url.empty() || hasUnsafeUrlCharacters(url)) return Origin::Invalid;
  if (url == std::string(OAUTH_ORIGIN) + "/login/device/code" ||
      url == std::string(OAUTH_ORIGIN) + "/login/oauth/access_token") {
    return Origin::OAuth;
  }
  if (hasPrefixPath(url, API_ORIGIN)) return Origin::Api;
  return Origin::Invalid;
}

bool maySendAuthorization(const std::string& url) { return originForUrl(url) == Origin::Api; }

std::string percentEncodePathSegment(const std::string& value) { return encode(value, true); }
std::string formEncode(const std::string& value) { return encode(value, false); }

}  // namespace GitHubHttpPolicy
