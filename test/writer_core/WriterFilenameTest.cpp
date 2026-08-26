#include <gtest/gtest.h>

#include <string>

#include "WriterFilename.h"

namespace {
using Result = WriterFilename::Result;

TEST(WriterFilenameTest, BuildsWriterMarkdownPathAndOwnsExtension) {
  std::string path;
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft-001.md", "Morning pages", path), Result::Ok);
  EXPECT_EQ(path, "/Writer/Morning pages.md");

  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft-001.md", "  Morning pages.MD  ", path), Result::Ok);
  EXPECT_EQ(path, "/Writer/Morning pages.md");
}

TEST(WriterFilenameTest, AcceptsUtf8AndBoundaryLength) {
  std::string path;
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", "Caf\xC3\xA9 notes", path), Result::Ok);
  EXPECT_EQ(path, "/Writer/Caf\xC3\xA9 notes.md");

  const std::string boundary(WriterFilename::MAX_STEM_BYTES, 'a');
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", boundary, path), Result::Ok);
  EXPECT_EQ(path, "/Writer/" + boundary + ".md");
}

TEST(WriterFilenameTest, ReportsUnchangedName) {
  std::string path;
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Notes.md", "Notes", path), Result::Unchanged);
  EXPECT_EQ(path, "/Writer/Notes.md");
}

TEST(WriterFilenameTest, RejectsEmptyAndOverlongNames) {
  std::string path = "stale";
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", "   ", path), Result::Empty);
  EXPECT_TRUE(path.empty());
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", ".md", path), Result::Empty);
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md",
                                             std::string(WriterFilename::MAX_STEM_BYTES + 1, 'a'), path),
            Result::TooLong);
}

TEST(WriterFilenameTest, RejectsUnsafePathCharactersAndHiddenNames) {
  constexpr char forbidden[] = {'/', '\\', ':', '*', '?', '"', '<', '>', '|', '\x1F', '\x7F'};
  for (const char character : forbidden) {
    std::string path;
    const std::string name = std::string("bad") + character + "name";
    EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", name, path), Result::InvalidCharacter)
        << "character byte " << static_cast<int>(static_cast<unsigned char>(character));
    EXPECT_TRUE(path.empty());
  }

  std::string path;
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", ".hidden", path), Result::InvalidCharacter);
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", "trailing.", path), Result::InvalidCharacter);
}

TEST(WriterFilenameTest, RejectsFatReservedNames) {
  constexpr const char* reserved[] = {"CON", "con", "PrN", "AUX", "nul", "COM1", "com9", "LPT1", "lPt9",
                                      "CON.notes", "lpt2.backup"};
  for (const char* name : reserved) {
    std::string path;
    EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", name, path), Result::ReservedName) << name;
  }

  std::string path;
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", "COM0", path), Result::Ok);
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", "COM10", path), Result::Ok);
  EXPECT_EQ(WriterFilename::buildRenamedPath("/Writer/Draft.md", "Console", path), Result::Ok);
}

TEST(WriterFilenameTest, RejectsPathsOutsideFlatWriterMarkdownDirectory) {
  constexpr const char* invalidPaths[] = {"/Draft.md",          "/Writer/",          "/Writer/.hidden.md",
                                          "/Writer/folder/a.md", "/Writer/Draft.txt", "/WriterX/Draft.md"};
  for (const char* currentPath : invalidPaths) {
    std::string path = "stale";
    EXPECT_EQ(WriterFilename::buildRenamedPath(currentPath, "New name", path), Result::InvalidPath) << currentPath;
    EXPECT_TRUE(path.empty());
  }
}

TEST(WriterFilenameTest, ExtractsDisplayStemFromPathOrFilename) {
  EXPECT_EQ(WriterFilename::stem("/Writer/Morning.md"), "Morning");
  EXPECT_EQ(WriterFilename::stem("Notes.MD"), "Notes");
  EXPECT_EQ(WriterFilename::stem("No extension"), "No extension");
}
}  // namespace
