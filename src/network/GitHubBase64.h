#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace GitHubBase64 {
size_t encodedLength(size_t bytes);
bool appendEncoded(std::string& destination, const uint8_t* bytes, size_t length);
std::string encode(const uint8_t* bytes, size_t length);
}  // namespace GitHubBase64
