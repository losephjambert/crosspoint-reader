#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace WriterBackup {

inline constexpr uint8_t SCHEMA_VERSION = 1;
inline constexpr size_t MAX_FILES = 64;
inline constexpr size_t MAX_FILE_BYTES = 32 * 1024;
inline constexpr size_t MAX_TOTAL_BYTES = MAX_FILES * MAX_FILE_BYTES;
inline constexpr size_t MAX_OWNER_BYTES = 100;
inline constexpr size_t MAX_REPOSITORY_BYTES = 100;
inline constexpr size_t MAX_TOKEN_BYTES = 512;
inline constexpr char BRANCH[] = "xteink-writer-backup";

enum class Result : uint8_t {
  Never,
  Success,
  Pending,
  NoWifi,
  Cancelled,
  AuthenticationRequired,
  RepositoryUnavailable,
  RateLimited,
  RemoteChanged,
  TlsError,
  NetworkError,
  InvalidRemote,
  StorageError,
  LowBattery,
};

enum class OperationType : uint8_t { None, Backup, Restore };
enum class PostAction : uint8_t { None, Home, Sleep };
enum class CloseReason : uint8_t { Manual, Home, ManualSleep, AutomaticSleep, BootRecovery };
enum class RestorePhase : uint8_t { Download, Promote };

struct Repository {
  uint64_t id = 0;
  std::string owner;
  std::string name;
  std::string defaultBranch;

  bool valid() const;
};

struct State {
  Repository repository;
  std::string lastSuccessfulCommit;
  bool pendingChanges = false;
  Result lastResult = Result::Never;

  bool configured() const { return repository.valid(); }
};

struct File {
  std::string name;
  uint32_t bytes = 0;
  std::string sha256;
  std::string blobSha;
};

struct Manifest {
  // False distinguishes a missing/corrupt local manifest from a deliberately
  // empty, valid snapshot. Unknown ancestry is never allowed to delete or
  // replace an existing remote Writer snapshot.
  bool ancestryKnown = false;
  std::string commit;
  std::vector<File> files;
};

struct Operation {
  OperationType type = OperationType::None;
  PostAction postAction = PostAction::None;
  CloseReason closeReason = CloseReason::Manual;
  // A paused restore keeps its resumable journal without forcing the backup
  // activity to reopen on every boot. Selecting Restore again clears this bit.
  bool paused = false;
  RestorePhase restorePhase = RestorePhase::Download;
  std::string remoteCommit;
  uint8_t nextFile = 0;
  bool useLocalAsSource = false;
};

enum class ChangeType : uint8_t { Put, Remove };
struct Change {
  ChangeType type = ChangeType::Put;
  File file;
};

enum class PlanStatus : uint8_t { Ready, NoChanges, UnknownAncestry, InvalidSnapshot };
struct Plan {
  PlanStatus status = PlanStatus::InvalidSnapshot;
  std::vector<Change> changes;
};

enum class AtomicRecoverySource : uint8_t { Current, Temporary, Backup, Missing };
enum class RemoteDecision : uint8_t { AdoptDesired, VerifyDesired, SafeUpdate, InitialUpdate, Conflict };
enum class DisplayStatus : uint8_t { SetUp, BackedUp, Pending, NoWifi, Reconnect, RemoteChanged, Error };

const char* resultName(Result result);
bool parseResult(const std::string& value, Result& result);
const char* operationName(OperationType operation);
bool parseOperation(const std::string& value, OperationType& operation);
const char* postActionName(PostAction action);
bool parsePostAction(const std::string& value, PostAction& action);
const char* closeReasonName(CloseReason reason);
bool parseCloseReason(const std::string& value, CloseReason& reason);
const char* restorePhaseName(RestorePhase phase);
bool parseRestorePhase(const std::string& value, RestorePhase& phase);

bool isHex(const std::string& value, size_t length);
bool isValidUtf8(const std::string& value);
bool isValidToken(const std::string& value);
bool isValidDraftFilename(const std::string& filename);
bool validateManifest(const Manifest& manifest, bool requireBlobShas = false);
bool sameSnapshot(const Manifest& left, const Manifest& right);
bool sameManagedSnapshot(const Manifest& left, const Manifest& right);
Plan buildPlan(const Manifest& local, const Manifest& remote, bool mayDelete);
AtomicRecoverySource chooseAtomicRecoverySource(bool currentExists, bool temporaryExists, bool backupExists);
RemoteDecision decideRemote(bool branchExists, const std::string& lastSuccessfulCommit, const Manifest* localAncestry,
                            const std::string& remoteHead, const Manifest& remote, const Manifest& desired,
                            bool useLocalAsSource);
DisplayStatus displayStatus(const State* state);

}  // namespace WriterBackup
