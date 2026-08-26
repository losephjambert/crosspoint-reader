#include "WriterFilename.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace {
constexpr std::string_view WRITER_PREFIX = "/Writer/";
constexpr std::string_view MARKDOWN_EXTENSION = ".md";

bool endsWithMarkdownExtension(const std::string_view value) {
  if (value.size() < MARKDOWN_EXTENSION.size()) return false;
  const size_t start = value.size() - MARKDOWN_EXTENSION.size();
  for (size_t i = 0; i < MARKDOWN_EXTENSION.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(value[start + i])) != MARKDOWN_EXTENSION[i]) return false;
  }
  return true;
}

std::string trimAsciiWhitespace(const std::string& value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) ++start;
  size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
  return value.substr(start, end - start);
}

bool containsInvalidCharacter(const std::string_view value) {
  return std::any_of(value.begin(), value.end(), [](const unsigned char byte) {
    if (byte < 0x20 || byte == 0x7F || byte == '/' || byte == '\\' || byte == ':' || byte == '*' || byte == '?' ||
        byte == '"' || byte == '<' || byte == '>' || byte == '|') {
      return true;
    }
    return false;
  });
}

bool equalsAsciiIgnoreCase(const std::string_view left, const std::string_view right) {
  if (left.size() != right.size()) return false;
  for (size_t i = 0; i < left.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(left[i])) !=
        std::tolower(static_cast<unsigned char>(right[i]))) {
      return false;
    }
  }
  return true;
}

bool isReservedFatName(const std::string_view stem) {
  const size_t dot = stem.find('.');
  const std::string_view base = stem.substr(0, dot);
  if (equalsAsciiIgnoreCase(base, "CON") || equalsAsciiIgnoreCase(base, "PRN") ||
      equalsAsciiIgnoreCase(base, "AUX") || equalsAsciiIgnoreCase(base, "NUL")) {
    return true;
  }
  if (base.size() != 4) return false;
  const std::string_view prefix = base.substr(0, 3);
  const char suffix = base[3];
  return suffix >= '1' && suffix <= '9' &&
         (equalsAsciiIgnoreCase(prefix, "COM") || equalsAsciiIgnoreCase(prefix, "LPT"));
}

bool isWriterMarkdownPath(const std::string_view path) {
  if (!path.starts_with(WRITER_PREFIX) || path.size() <= WRITER_PREFIX.size() + MARKDOWN_EXTENSION.size()) return false;
  const std::string_view filename = path.substr(WRITER_PREFIX.size());
  return filename.find('/') == std::string_view::npos && filename.find('\\') == std::string_view::npos &&
         filename.front() != '.' && endsWithMarkdownExtension(filename);
}
}  // namespace

WriterFilename::Result WriterFilename::buildRenamedPath(const std::string& currentPath,
                                                        const std::string& enteredName,
                                                        std::string& renamedPath) {
  renamedPath.clear();
  if (!isWriterMarkdownPath(currentPath)) return Result::InvalidPath;

  std::string normalized = trimAsciiWhitespace(enteredName);
  if (endsWithMarkdownExtension(normalized)) {
    normalized.resize(normalized.size() - MARKDOWN_EXTENSION.size());
    normalized = trimAsciiWhitespace(normalized);
  }
  if (normalized.empty()) return Result::Empty;
  if (normalized.size() > MAX_STEM_BYTES) return Result::TooLong;
  if (normalized.front() == '.' || normalized.back() == '.' || containsInvalidCharacter(normalized)) {
    return Result::InvalidCharacter;
  }
  if (isReservedFatName(normalized)) return Result::ReservedName;

  renamedPath.reserve(WRITER_PREFIX.size() + normalized.size() + MARKDOWN_EXTENSION.size());
  renamedPath.assign(WRITER_PREFIX);
  renamedPath.append(normalized);
  renamedPath.append(MARKDOWN_EXTENSION);
  return renamedPath == currentPath ? Result::Unchanged : Result::Ok;
}

std::string WriterFilename::stem(const std::string& filenameOrPath) {
  const size_t slash = filenameOrPath.find_last_of("/\\");
  const size_t start = slash == std::string::npos ? 0 : slash + 1;
  std::string result = filenameOrPath.substr(start);
  if (endsWithMarkdownExtension(result)) result.resize(result.size() - MARKDOWN_EXTENSION.size());
  return result;
}
