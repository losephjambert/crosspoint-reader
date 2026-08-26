#pragma once

#include <cstddef>
#include <string>

class WriterFilename final {
 public:
  static constexpr size_t MAX_STEM_BYTES = 120;

  enum class Result { Ok, Unchanged, Empty, TooLong, InvalidCharacter, InvalidPath, ReservedName };

  // Build a safe /Writer/<name>.md path from user-entered text. The caller may
  // include .md; Writer owns the extension and never permits subdirectories.
  static Result buildRenamedPath(const std::string& currentPath, const std::string& enteredName,
                                 std::string& renamedPath);

  // Filename without its final Markdown extension, for list and rename fields.
  static std::string stem(const std::string& filenameOrPath);
};
