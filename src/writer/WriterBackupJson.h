#pragma once

#include <string>

#include "WriterBackupTypes.h"

namespace WriterBackupJson {

bool serializeState(const WriterBackup::State& state, std::string& json);
bool parseState(const std::string& json, WriterBackup::State& state);

bool serializeLocalManifest(const WriterBackup::Manifest& manifest, std::string& json);
bool parseLocalManifest(const std::string& json, WriterBackup::Manifest& manifest);

bool serializeRemoteManifest(const WriterBackup::Manifest& manifest, std::string& json);
bool parseRemoteManifest(const std::string& json, WriterBackup::Manifest& manifest);

bool serializeOperation(const WriterBackup::Operation& operation, std::string& json);
bool parseOperation(const std::string& json, WriterBackup::Operation& operation);

}  // namespace WriterBackupJson
