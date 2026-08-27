#include "GitHubTokenStore.h"

#include <Preferences.h>

#include <algorithm>
#include <vector>

#include "WriterBackupTypes.h"

namespace {
constexpr char NAMESPACE[] = "wr_cloud";
constexpr char REFRESH_KEY[] = "refresh";
}  // namespace

bool GitHubTokenStore::validToken(const std::string& token) { return WriterBackup::isValidToken(token); }

bool GitHubTokenStore::loadRefreshToken(std::string& token) {
  token.clear();
  Preferences preferences;
  if (!preferences.begin(NAMESPACE, true)) return false;
  const size_t storedLength = preferences.getStringLength(REFRESH_KEY);
  if (storedLength <= 1 || storedLength > WriterBackup::MAX_TOKEN_BYTES + 1) {
    preferences.end();
    return false;
  }
  std::vector<char> buffer(storedLength, '\0');
  const size_t read = preferences.getString(REFRESH_KEY, buffer.data(), buffer.size());
  preferences.end();
  if (read != storedLength || buffer.back() != '\0') {
    std::fill(buffer.begin(), buffer.end(), '\0');
    return false;
  }
  token.assign(buffer.data(), storedLength - 1);
  std::fill(buffer.begin(), buffer.end(), '\0');
  if (!validToken(token)) {
    token.clear();
    return false;
  }
  return true;
}

bool GitHubTokenStore::saveRefreshToken(const std::string& token) {
  if (!validToken(token)) return false;
  Preferences preferences;
  if (!preferences.begin(NAMESPACE, false)) return false;
  const size_t written = preferences.putString(REFRESH_KEY, token.c_str());
  preferences.end();
  return written == token.size();
}

bool GitHubTokenStore::clear() {
  Preferences preferences;
  if (!preferences.begin(NAMESPACE, false)) return false;
  const bool ok = preferences.clear();
  preferences.end();
  return ok;
}
