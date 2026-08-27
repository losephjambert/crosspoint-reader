#pragma once

#include <string>

namespace GitHubHttpPolicy {

enum class Origin { Invalid, OAuth, Api };

Origin originForUrl(const std::string& url);
bool maySendAuthorization(const std::string& url);
std::string percentEncodePathSegment(const std::string& value);
std::string formEncode(const std::string& value);

}  // namespace GitHubHttpPolicy
