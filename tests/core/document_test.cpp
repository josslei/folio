#include "folio/core/document.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace {

using folio::core::Document;
using folio::core::Id;
using folio::core::Privacy;
using folio::core::Tag;
using folio::core::Timestamp;
using folio::core::TimestampContext;

TEST(DocumentTest, StartsUnfiledWithNormalPrivacyAndCreationContext) {
  const TimestampContext created{Timestamp{std::chrono::seconds{100}}, "Asia/Shanghai",
                                 std::string("Shanghai")};
  const Document document("Idea", "A note", created);
  const Document another("Idea", "A note", created);

  EXPECT_NE(document.id(), another.id());
  EXPECT_EQ(document.title(), "Idea");
  EXPECT_EQ(document.content(), "A note");
  EXPECT_EQ(document.created().timestamp, created.timestamp);
  EXPECT_EQ(document.created().timezone, created.timezone);
  EXPECT_EQ(document.created().location, created.location);
  EXPECT_EQ(document.modified().timestamp, created.timestamp);
  EXPECT_EQ(document.modified().timezone, created.timezone);
  EXPECT_EQ(document.modified().location, created.location);
  EXPECT_TRUE(document.tags().empty());
  EXPECT_FALSE(document.directory_id().has_value());
  EXPECT_EQ(document.privacy(), Privacy::Normal);
}

TEST(DocumentTest, EditsPreserveIdentityAndCreationContext) {
  const TimestampContext created{Timestamp{std::chrono::seconds{100}}, "UTC", std::nullopt};
  Document document("First", "Original", created);
  const Id original_id = document.id();
  const TimestampContext modified{Timestamp{std::chrono::seconds{200}}, "Europe/Paris",
                                  std::string("Paris")};

  document.edit("Caf\u00e9 idea", "Updated", modified);
  document.set_tags({Tag{"idea"}, Tag{"work"}}, modified);

  EXPECT_EQ(document.id(), original_id);
  EXPECT_EQ(document.created().timestamp, created.timestamp);
  EXPECT_EQ(document.created().timezone, created.timezone);
  EXPECT_EQ(document.created().location, created.location);
  EXPECT_EQ(document.modified().timestamp, modified.timestamp);
  EXPECT_EQ(document.modified().timezone, modified.timezone);
  EXPECT_EQ(document.modified().location, modified.location);
  EXPECT_EQ(document.title(), "Caf\u00e9 idea");
  EXPECT_EQ(document.content(), "Updated");
  EXPECT_EQ(document.tags(), (std::vector<Tag>{Tag{"idea"}, Tag{"work"}}));
  EXPECT_EQ(document.privacy(), Privacy::Normal);
}

TEST(DocumentTest, AcceptsExplicitPrivacyAtCreation) {
  const TimestampContext created{Timestamp{std::chrono::seconds{100}}, "UTC", std::nullopt};
  const Document document("Idea", "", created, Privacy::Protected);

  EXPECT_EQ(document.privacy(), Privacy::Protected);
}

TEST(DocumentTest, DirectoryCanBeAssignedReplacedAndCleared) {
  const TimestampContext created{Timestamp{std::chrono::seconds{100}}, "UTC", std::nullopt};
  const TimestampContext modified{Timestamp{std::chrono::seconds{200}}, "UTC", std::nullopt};
  Document document("Title", "", created);
  const Id original_id = document.id();
  const Id first_directory = Id::generate();
  const Id second_directory = Id::generate();

  document.set_directory_id(first_directory, modified);
  ASSERT_TRUE(document.directory_id().has_value());
  EXPECT_EQ(*document.directory_id(), first_directory);

  document.set_directory_id(second_directory, modified);
  ASSERT_TRUE(document.directory_id().has_value());
  EXPECT_EQ(*document.directory_id(), second_directory);

  document.set_directory_id(std::nullopt, modified);
  EXPECT_FALSE(document.directory_id().has_value());
  EXPECT_EQ(document.id(), original_id);
  EXPECT_EQ(document.created().timestamp, created.timestamp);
  EXPECT_EQ(document.modified().timestamp, modified.timestamp);
}

TEST(DocumentTest, SnapshotRestorePreservesAllFieldsAndExactContexts) {
  const TimestampContext created{Timestamp{std::chrono::milliseconds{123456789}}, "Asia/Shanghai",
                                 std::string("Shanghai")};
  const TimestampContext modified{Timestamp{std::chrono::milliseconds{987654321}}, "Europe/Paris",
                                  std::string("Paris")};
  Document document("Initial", "Initial body", created, Privacy::Protected);
  document.edit("Caf\u00e9 idea", "Revised body", modified);
  document.set_tags({Tag{"idea"}, Tag{"\xE7\xAC\x94\xE8\xAE\xB0"}}, modified);
  const Id directory = Id::generate();
  document.set_directory_id(directory, modified);
  const auto snapshot = document.snapshot();

  const auto restored = Document::restore(snapshot);
  const auto restored_snapshot = restored.snapshot();

  EXPECT_EQ(restored_snapshot.common.id, snapshot.common.id);
  EXPECT_EQ(restored_snapshot.common.created.timestamp, snapshot.common.created.timestamp);
  EXPECT_EQ(restored_snapshot.common.created.timezone, snapshot.common.created.timezone);
  EXPECT_EQ(restored_snapshot.common.created.location, snapshot.common.created.location);
  EXPECT_EQ(restored_snapshot.common.modified.timestamp, snapshot.common.modified.timestamp);
  EXPECT_EQ(restored_snapshot.common.modified.timezone, snapshot.common.modified.timezone);
  EXPECT_EQ(restored_snapshot.common.modified.location, snapshot.common.modified.location);
  EXPECT_EQ(restored_snapshot.common.title, snapshot.common.title);
  EXPECT_EQ(restored_snapshot.content, snapshot.content);
  EXPECT_EQ(restored_snapshot.common.tags, snapshot.common.tags);
  EXPECT_EQ(restored_snapshot.directory_id, snapshot.directory_id);
  EXPECT_EQ(restored_snapshot.common.privacy, snapshot.common.privacy);
  EXPECT_EQ(document.snapshot().common.modified.timestamp, modified.timestamp);
  EXPECT_EQ(document.snapshot().directory_id, std::optional<Id>{directory});
}

TEST(DocumentTest, RestoreRejectsInvalidPrivacy) {
  const TimestampContext created{Timestamp{std::chrono::seconds{100}}, "UTC", std::nullopt};
  const Document document("Idea", "Body", created);
  auto snapshot = document.snapshot();
  snapshot.common.privacy = static_cast<Privacy>(99);

  EXPECT_THROW((void)Document::restore(snapshot), std::invalid_argument);
}

} // namespace
