#pragma once

#include <string>

class GitHubTokenStore final {
 public:
  static bool loadRefreshToken(std::string& token);
  static bool saveRefreshToken(const std::string& token);
  static bool clear();
  static bool validToken(const std::string& token);
};
