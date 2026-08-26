#pragma once

#include <cstddef>
#include <cstdint>

struct WriterKeyboardConfig final {
  static constexpr size_t ADDRESS_CAPACITY = 18;
  static constexpr size_t NAME_CAPACITY = 48;

  char address[ADDRESS_CAPACITY] = {};
  char name[NAME_CAPACITY] = {};
  uint8_t addressType = 0;

  bool valid() const;
  bool set(const char* newAddress, uint8_t newAddressType, const char* newName);
  size_t serialize(char* output, size_t outputCapacity) const;
  static bool parse(const char* input, size_t inputLength, WriterKeyboardConfig& output);
};
