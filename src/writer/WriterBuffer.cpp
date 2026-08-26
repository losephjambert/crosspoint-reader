#include "WriterBuffer.h"

#include <Memory.h>

#include <cstring>

bool WriterBuffer::begin(const size_t requestedCapacity) {
  if (requestedCapacity == 0) return false;

  auto newStorage = makeUniqueNoThrow<char[]>(requestedCapacity + 1);
  if (!newStorage) return false;

  storage = std::move(newStorage);
  capacity = requestedCapacity;
  clear();
  return true;
}

bool WriterBuffer::load(const char* bytes, const size_t byteCount) {
  if (!storage || (!bytes && byteCount != 0) || byteCount > capacity) return false;
  if (byteCount != 0 && bytes != storage.get()) memcpy(storage.get(), bytes, byteCount);
  length = byteCount;
  cursor = byteCount;
  storage[length] = '\0';
  return true;
}

void WriterBuffer::clear() {
  length = 0;
  cursor = 0;
  if (storage) storage[0] = '\0';
}

bool WriterBuffer::insert(const std::string_view bytes) {
  if (!storage || bytes.empty()) return bytes.empty();
  if (bytes.size() > remaining()) return false;

  char* bytesPtr = storage.get();
  memmove(bytesPtr + cursor + bytes.size(), bytesPtr + cursor, length - cursor);
  memcpy(bytesPtr + cursor, bytes.data(), bytes.size());
  cursor += bytes.size();
  length += bytes.size();
  storage[length] = '\0';
  return true;
}

size_t WriterBuffer::previousCodepoint(const char* bytes, size_t position) {
  if (!bytes || position == 0) return 0;
  --position;
  while (position > 0 && (static_cast<unsigned char>(bytes[position]) & 0xC0) == 0x80) --position;
  return position;
}

size_t WriterBuffer::nextCodepoint(const char* bytes, const size_t byteCount, size_t position) {
  if (!bytes || position >= byteCount) return byteCount;
  ++position;
  while (position < byteCount && (static_cast<unsigned char>(bytes[position]) & 0xC0) == 0x80) ++position;
  return position;
}

bool WriterBuffer::backspace() {
  if (!storage || cursor == 0) return false;
  char* bytesPtr = storage.get();
  const size_t previous = previousCodepoint(bytesPtr, cursor);
  const size_t removed = cursor - previous;
  memmove(bytesPtr + previous, bytesPtr + cursor, length - cursor);
  cursor = previous;
  length -= removed;
  storage[length] = '\0';
  return true;
}

bool WriterBuffer::deleteForward() {
  if (!storage || cursor >= length) return false;
  char* bytesPtr = storage.get();
  const size_t next = nextCodepoint(bytesPtr, length, cursor);
  memmove(bytesPtr + cursor, bytesPtr + next, length - next);
  length -= next - cursor;
  storage[length] = '\0';
  return true;
}

bool WriterBuffer::moveLeft() {
  if (!storage || cursor == 0) return false;
  cursor = previousCodepoint(storage.get(), cursor);
  return true;
}

bool WriterBuffer::moveRight() {
  if (!storage || cursor >= length) return false;
  cursor = nextCodepoint(storage.get(), length, cursor);
  return true;
}

size_t WriterBuffer::lineStart(size_t position) const {
  while (position > 0 && storage[position - 1] != '\n') --position;
  return position;
}

size_t WriterBuffer::lineEnd(size_t position) const {
  while (position < length && storage[position] != '\n') position = nextCodepoint(storage.get(), length, position);
  return position;
}

size_t WriterBuffer::codepointColumn(const size_t start, const size_t position) const {
  size_t column = 0;
  size_t current = start;
  while (current < position) {
    current = nextCodepoint(storage.get(), length, current);
    ++column;
  }
  return column;
}

size_t WriterBuffer::positionAtColumn(const size_t start, const size_t end, const size_t column) const {
  size_t current = start;
  size_t currentColumn = 0;
  while (current < end && currentColumn < column) {
    current = nextCodepoint(storage.get(), length, current);
    ++currentColumn;
  }
  return current;
}

bool WriterBuffer::moveUp() {
  if (!storage) return false;
  const size_t currentStart = lineStart(cursor);
  if (currentStart == 0) return false;
  const size_t column = codepointColumn(currentStart, cursor);
  const size_t previousEnd = currentStart - 1;
  const size_t previousStart = lineStart(previousEnd);
  cursor = positionAtColumn(previousStart, previousEnd, column);
  return true;
}

bool WriterBuffer::moveDown() {
  if (!storage) return false;
  const size_t currentStart = lineStart(cursor);
  const size_t currentEnd = lineEnd(cursor);
  if (currentEnd == length) return false;
  const size_t column = codepointColumn(currentStart, cursor);
  const size_t nextStart = currentEnd + 1;
  const size_t nextEnd = lineEnd(nextStart);
  cursor = positionAtColumn(nextStart, nextEnd, column);
  return true;
}

bool WriterBuffer::moveLineStart() {
  if (!storage) return false;
  const size_t original = cursor;
  cursor = lineStart(cursor);
  return cursor != original;
}

bool WriterBuffer::moveLineEnd() {
  if (!storage) return false;
  const size_t original = cursor;
  cursor = lineEnd(cursor);
  return cursor != original;
}

void WriterBuffer::moveDocumentStart() { cursor = 0; }

void WriterBuffer::moveDocumentEnd() { cursor = length; }
