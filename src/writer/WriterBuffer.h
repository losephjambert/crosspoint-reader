#pragma once

#include <cstddef>
#include <memory>
#include <string_view>

class WriterBuffer final {
 public:
  WriterBuffer() = default;

  bool begin(size_t capacity);
  bool load(const char* bytes, size_t length);
  void clear();

  bool insert(std::string_view bytes);
  bool backspace();
  bool deleteForward();
  bool moveLeft();
  bool moveRight();
  bool moveUp();
  bool moveDown();
  bool moveLineStart();
  bool moveLineEnd();
  void moveDocumentStart();
  void moveDocumentEnd();

  const char* data() const { return storage.get(); }
  char* mutableData() { return storage.get(); }
  size_t size() const { return length; }
  size_t maxSize() const { return capacity; }
  size_t cursorPosition() const { return cursor; }
  size_t remaining() const { return capacity - length; }
  bool empty() const { return length == 0; }
  bool full() const { return length == capacity; }
  bool ready() const { return storage != nullptr; }

 private:
  static size_t previousCodepoint(const char* bytes, size_t position);
  static size_t nextCodepoint(const char* bytes, size_t length, size_t position);
  size_t lineStart(size_t position) const;
  size_t lineEnd(size_t position) const;
  size_t codepointColumn(size_t start, size_t position) const;
  size_t positionAtColumn(size_t start, size_t end, size_t column) const;

  std::unique_ptr<char[]> storage;
  size_t capacity = 0;
  size_t length = 0;
  size_t cursor = 0;
};
