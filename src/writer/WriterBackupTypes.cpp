#include "WriterBackupTypes.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace WriterBackup {
namespace {

template <typename Enum, size_t N>
const char* enumName(const Enum value, const std::array<std::pair<Enum, const char*>, N>& values) {
  const auto it = std::find_if(values.begin(), values.end(), [value](const auto& item) { return item.first == value; });
  return it == values.end() ? "unknown" : it->second;
}

template <typename Enum, size_t N>
bool parseEnum(const std::string& value, Enum& result, const std::array<std::pair<Enum, const char*>, N>& values) {
  const auto it =
      std::find_if(values.begin(), values.end(), [&value](const auto& item) { return value == item.second; });
  if (it == values.end()) return false;
  result = it->first;
  return true;
}

constexpr std::array RESULT_NAMES = {
    std::pair{Result::Never, "never"},
    std::pair{Result::Success, "success"},
    std::pair{Result::Pending, "pending"},
    std::pair{Result::NoWifi, "no_wifi"},
    std::pair{Result::Cancelled, "cancelled"},
    std::pair{Result::AuthenticationRequired, "authentication_required"},
    std::pair{Result::RepositoryUnavailable, "repository_unavailable"},
    std::pair{Result::RateLimited, "rate_limited"},
    std::pair{Result::RemoteChanged, "remote_changed"},
    std::pair{Result::TlsError, "tls_error"},
    std::pair{Result::NetworkError, "network_error"},
    std::pair{Result::InvalidRemote, "invalid_remote"},
    std::pair{Result::StorageError, "storage_error"},
    std::pair{Result::LowBattery, "low_battery"},
};
constexpr std::array OPERATION_NAMES = {std::pair{OperationType::None, "none"},
                                        std::pair{OperationType::Backup, "backup"},
                                        std::pair{OperationType::Restore, "restore"}};
constexpr std::array POST_ACTION_NAMES = {std::pair{PostAction::None, "none"}, std::pair{PostAction::Home, "home"},
                                          std::pair{PostAction::Sleep, "sleep"}};
constexpr std::array CLOSE_REASON_NAMES = {
    std::pair{CloseReason::Manual, "manual"},
    std::pair{CloseReason::Home, "home"},
    std::pair{CloseReason::ManualSleep, "manual_sleep"},
    std::pair{CloseReason::AutomaticSleep, "automatic_sleep"},
    std::pair{CloseReason::BootRecovery, "boot_recovery"},
};
constexpr std::array RESTORE_PHASE_NAMES = {std::pair{RestorePhase::Download, "download"},
                                            std::pair{RestorePhase::Promote, "promote"}};

bool asciiEqualIgnoreCase(const std::string_view left, const std::string_view right) {
  if (left.size() != right.size()) return false;
  for (size_t i = 0; i < left.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(left[i])) != std::tolower(static_cast<unsigned char>(right[i]))) {
      return false;
    }
  }
  return true;
}

bool reservedFatStem(const std::string_view stem) {
  const std::string_view base = stem.substr(0, stem.find('.'));
  if (asciiEqualIgnoreCase(base, "CON") || asciiEqualIgnoreCase(base, "PRN") || asciiEqualIgnoreCase(base, "AUX") ||
      asciiEqualIgnoreCase(base, "NUL")) {
    return true;
  }
  if (base.size() != 4 || base[3] < '1' || base[3] > '9') return false;
  return asciiEqualIgnoreCase(base.substr(0, 3), "COM") || asciiEqualIgnoreCase(base.substr(0, 3), "LPT");
}

bool fileLess(const File& left, const File& right) { return left.name < right.name; }

}  // namespace

bool Repository::valid() const {
  if (id == 0 || owner.empty() || owner.size() > MAX_OWNER_BYTES || name.empty() ||
      name.size() > MAX_REPOSITORY_BYTES || defaultBranch.empty() || defaultBranch.size() > 255) {
    return false;
  }
  const auto safe = [](const std::string& value) {
    return std::all_of(value.begin(), value.end(), [](const unsigned char byte) {
      return std::isalnum(byte) || byte == '-' || byte == '_' || byte == '.';
    });
  };
  return safe(owner) && safe(name) && defaultBranch.find("..") == std::string::npos && defaultBranch.front() != '/' &&
         defaultBranch.back() != '/' && defaultBranch.find(' ') == std::string::npos;
}

const char* resultName(const Result result) { return enumName(result, RESULT_NAMES); }
bool parseResult(const std::string& value, Result& result) { return parseEnum(value, result, RESULT_NAMES); }
const char* operationName(const OperationType operation) { return enumName(operation, OPERATION_NAMES); }
bool parseOperation(const std::string& value, OperationType& operation) {
  return parseEnum(value, operation, OPERATION_NAMES);
}
const char* postActionName(const PostAction action) { return enumName(action, POST_ACTION_NAMES); }
bool parsePostAction(const std::string& value, PostAction& action) {
  return parseEnum(value, action, POST_ACTION_NAMES);
}
const char* closeReasonName(const CloseReason reason) { return enumName(reason, CLOSE_REASON_NAMES); }
bool parseCloseReason(const std::string& value, CloseReason& reason) {
  return parseEnum(value, reason, CLOSE_REASON_NAMES);
}
const char* restorePhaseName(const RestorePhase phase) { return enumName(phase, RESTORE_PHASE_NAMES); }
bool parseRestorePhase(const std::string& value, RestorePhase& phase) {
  return parseEnum(value, phase, RESTORE_PHASE_NAMES);
}

bool isHex(const std::string& value, const size_t length) {
  return value.size() == length && std::all_of(value.begin(), value.end(), [](const unsigned char byte) {
           return (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f');
         });
}

bool isValidUtf8(const std::string& value) {
  size_t index = 0;
  while (index < value.size()) {
    const uint8_t first = static_cast<uint8_t>(value[index++]);
    if (first < 0x80) continue;
    uint32_t codepoint = 0;
    size_t continuation = 0;
    if ((first & 0xE0) == 0xC0) {
      codepoint = first & 0x1F;
      continuation = 1;
      if (codepoint < 2) return false;
    } else if ((first & 0xF0) == 0xE0) {
      codepoint = first & 0x0F;
      continuation = 2;
    } else if ((first & 0xF8) == 0xF0) {
      codepoint = first & 0x07;
      continuation = 3;
    } else {
      return false;
    }
    if (index + continuation > value.size()) return false;
    for (size_t i = 0; i < continuation; ++i) {
      const uint8_t byte = static_cast<uint8_t>(value[index++]);
      if ((byte & 0xC0) != 0x80) return false;
      codepoint = (codepoint << 6) | (byte & 0x3F);
    }
    if ((continuation == 2 && codepoint < 0x800) || (continuation == 3 && codepoint < 0x10000) ||
        codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
      return false;
    }
  }
  return true;
}

bool isValidToken(const std::string& value) {
  return !value.empty() && value.size() <= MAX_TOKEN_BYTES &&
         std::all_of(value.begin(), value.end(), [](const unsigned char byte) {
           return std::isalnum(byte) || byte == '_' || byte == '-' || byte == '.';
         });
}

bool isValidDraftFilename(const std::string& filename) {
  if (!isValidUtf8(filename) || filename.size() <= 3 || filename.size() > 124 || filename.front() == '.' ||
      filename.ends_with(" ") || filename.ends_with(".")) {
    return false;
  }
  if (!filename.ends_with(".md")) return false;
  std::string_view stem{filename};
  stem.remove_suffix(3);
  if (stem.empty() || stem.size() > 120 || stem == "." || stem == ".." || reservedFatStem(stem)) return false;
  return std::none_of(filename.begin(), filename.end(), [](const unsigned char byte) {
    return byte < 0x20 || byte == 0x7F || byte == '/' || byte == '\\' || byte == ':' || byte == '*' || byte == '?' ||
           byte == '"' || byte == '<' || byte == '>' || byte == '|';
  });
}

bool validateManifest(const Manifest& manifest, const bool requireBlobShas) {
  if (!manifest.ancestryKnown || manifest.files.size() > MAX_FILES ||
      (!manifest.commit.empty() && !isHex(manifest.commit, 40))) {
    return false;
  }
  size_t total = 0;
  std::vector<std::string> folded;
  folded.reserve(manifest.files.size());
  for (const auto& file : manifest.files) {
    if (!isValidDraftFilename(file.name) || file.bytes > MAX_FILE_BYTES || !isHex(file.sha256, 64) ||
        (requireBlobShas && !isHex(file.blobSha, 40)) || (!file.blobSha.empty() && !isHex(file.blobSha, 40))) {
      return false;
    }
    total += file.bytes;
    if (total > MAX_TOTAL_BYTES) return false;
    std::string name = file.name;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](const unsigned char byte) { return static_cast<char>(std::tolower(byte)); });
    if (std::find(folded.begin(), folded.end(), name) != folded.end()) return false;
    folded.push_back(std::move(name));
  }
  return true;
}

bool sameSnapshot(const Manifest& left, const Manifest& right) {
  if (!validateManifest(left) || !validateManifest(right) || left.files.size() != right.files.size()) return false;
  auto leftFiles = left.files;
  auto rightFiles = right.files;
  std::sort(leftFiles.begin(), leftFiles.end(), fileLess);
  std::sort(rightFiles.begin(), rightFiles.end(), fileLess);
  for (size_t i = 0; i < leftFiles.size(); ++i) {
    if (leftFiles[i].name != rightFiles[i].name || leftFiles[i].bytes != rightFiles[i].bytes ||
        leftFiles[i].sha256 != rightFiles[i].sha256) {
      return false;
    }
  }
  return true;
}

bool sameManagedSnapshot(const Manifest& left, const Manifest& right) {
  if (!validateManifest(left, true) || !validateManifest(right, true) || !sameSnapshot(left, right)) return false;
  auto leftFiles = left.files;
  auto rightFiles = right.files;
  std::sort(leftFiles.begin(), leftFiles.end(), fileLess);
  std::sort(rightFiles.begin(), rightFiles.end(), fileLess);
  for (size_t i = 0; i < leftFiles.size(); ++i) {
    if (leftFiles[i].blobSha != rightFiles[i].blobSha) return false;
  }
  return true;
}

Plan buildPlan(const Manifest& local, const Manifest& remote, const bool mayDelete) {
  Plan result;
  if (!validateManifest(local) || !validateManifest(remote)) return result;
  if (!mayDelete && !remote.files.empty()) {
    result.status = PlanStatus::UnknownAncestry;
    return result;
  }
  for (const auto& localFile : local.files) {
    const auto remoteFile = std::find_if(remote.files.begin(), remote.files.end(),
                                         [&localFile](const File& file) { return file.name == localFile.name; });
    if (remoteFile == remote.files.end() || remoteFile->bytes != localFile.bytes ||
        remoteFile->sha256 != localFile.sha256) {
      result.changes.push_back({ChangeType::Put, localFile});
    }
  }
  if (mayDelete) {
    for (const auto& remoteFile : remote.files) {
      const auto localFile = std::find_if(local.files.begin(), local.files.end(),
                                          [&remoteFile](const File& file) { return file.name == remoteFile.name; });
      if (localFile == local.files.end()) result.changes.push_back({ChangeType::Remove, remoteFile});
    }
  }
  result.status = result.changes.empty() ? PlanStatus::NoChanges : PlanStatus::Ready;
  return result;
}

AtomicRecoverySource chooseAtomicRecoverySource(const bool currentExists, const bool temporaryExists,
                                                const bool backupExists) {
  if (currentExists) return AtomicRecoverySource::Current;
  if (temporaryExists) return AtomicRecoverySource::Temporary;
  if (backupExists) return AtomicRecoverySource::Backup;
  return AtomicRecoverySource::Missing;
}

RemoteDecision decideRemote(const bool branchExists, const std::string& lastSuccessfulCommit,
                            const Manifest* localAncestry, const std::string& remoteHead, const Manifest& remote,
                            const Manifest& desired, const bool useLocalAsSource) {
  if (!branchExists) return lastSuccessfulCommit.empty() ? RemoteDecision::InitialUpdate : RemoteDecision::Conflict;
  if (sameSnapshot(remote, desired)) {
    if (lastSuccessfulCommit == remoteHead || (localAncestry && sameManagedSnapshot(*localAncestry, remote))) {
      return RemoteDecision::AdoptDesired;
    }
    return RemoteDecision::VerifyDesired;
  }
  if (useLocalAsSource || lastSuccessfulCommit == remoteHead ||
      (localAncestry && sameManagedSnapshot(*localAncestry, remote))) {
    return RemoteDecision::SafeUpdate;
  }
  return RemoteDecision::Conflict;
}

DisplayStatus displayStatus(const State* state) {
  if (!state || !state->configured()) return DisplayStatus::SetUp;
  if (state->lastResult == Result::AuthenticationRequired) return DisplayStatus::Reconnect;
  if (state->lastResult == Result::RemoteChanged) return DisplayStatus::RemoteChanged;
  if (state->pendingChanges) {
    if (state->lastResult == Result::NoWifi) return DisplayStatus::NoWifi;
    return DisplayStatus::Pending;
  }
  if (state->lastResult == Result::Success) return DisplayStatus::BackedUp;
  return DisplayStatus::Error;
}

}  // namespace WriterBackup
