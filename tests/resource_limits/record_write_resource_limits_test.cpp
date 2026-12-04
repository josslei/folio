#include "operations/record_write_recovery.hpp"
#include <folio/core/document.hpp>
#include <gtest/gtest.h>

namespace {
namespace fs = std::filesystem;
namespace storage = folio::core::storage;
namespace rec = folio::recovery;
namespace rt = folio::application::internal;
void large_payload(bool directory) {
#ifdef _WIN32
  GTEST_SKIP() << "Protected Record writes require directory durability";
#endif
  const auto root = fs::weakly_canonical(
      fs::temp_directory_path() / ("folio-write-bound-" + folio::core::Id::generate().to_string()));
  struct Cleanup {
    fs::path root;
    ~Cleanup() {
      std::error_code ec;
      fs::remove_all(root, ec);
    }
  } cleanup{root};
  folio::config::StoragePaths paths{root / "normal",
                                    root / "vault",
                                    {root / "config", root / "data", root / "state", root / "cache",
                                     root / "logs", root / "runtime"}};
  auto acquired = rec::RecoverySystem::initialize(paths);
  ASSERT_TRUE(std::holds_alternative<std::unique_ptr<rec::RecoverySystem>>(acquired));
  auto system = std::get<std::unique_ptr<rec::RecoverySystem>>(std::move(acquired));
  storage::NormalRepository repository(paths.normal_root);
  folio::core::TimestampContext time{
      folio::core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  auto snapshot = folio::core::Document{"large protected Record",
                                        std::string(directory ? 0 : 20 * 1024 * 1024, 'p'), time}
                      .snapshot();
  auto folder = folio::core::Directory{folio::core::DirectoryKind::Document,
                                       std::string(directory ? 20 * 1024 * 1024 : 0, 'd')}
                    .snapshot();
  rt::JournalEffect evidence;
  {
    rt::EntryWriteResponsibility responsibility(evidence);
    const auto protect = [&](storage::NormalRepository::WriteInformation info,
                             std::string_view bytes) {
      return responsibility.establish(std::move(info), bytes);
    };
    auto created = directory ? repository.create_directory(folder.kind, folder, {}, {}, protect)
                             : repository.create_document(snapshot, {}, {}, protect);
    ASSERT_TRUE(std::holds_alternative<std::monostate>(created));
    auto observed = system->journal().enumerate();
    ASSERT_TRUE(std::holds_alternative<std::vector<rec::TicketObservation>>(observed));
    ASSERT_EQ(std::get<std::vector<rec::TicketObservation>>(observed).size(), 1u);
    auto access = system->journal().access(evidence.evidence.ticket_id);
    ASSERT_TRUE(std::holds_alternative<rec::Ticket>(access));
    auto history = std::get<rec::Ticket>(access).history();
    ASSERT_TRUE(std::holds_alternative<rec::TicketHistory>(history));
    EXPECT_LT(std::get<rec::TicketHistory>(history).events.front().information.size(), 64 * 1024u);
    EXPECT_TRUE(std::holds_alternative<std::monostate>(responsibility.close()));
  }
  if (directory) {
    auto loaded = repository.load_directory(folder.kind, folder.id);
    ASSERT_TRUE(std::holds_alternative<folio::core::Directory::Snapshot>(loaded));
    EXPECT_EQ(std::get<folio::core::Directory::Snapshot>(loaded).name, folder.name);
  } else {
    auto loaded = repository.load_document(snapshot.common.id);
    ASSERT_TRUE(std::holds_alternative<folio::core::Document::Snapshot>(loaded));
    EXPECT_EQ(std::get<folio::core::Document::Snapshot>(loaded).content, snapshot.content);
  }
  EXPECT_TRUE(std::holds_alternative<std::monostate>(system->finalize()));
}
TEST(RecordWriteResourceLimitsTest,
     IntendedPayloadAboveWholeTicketBudgetUsesIndependentProtection) {
  large_payload(false);
}
TEST(DirectoryWriteResourceLimitsTest, MetadataAboveWholeTicketBudgetUsesIndependentProtection) {
  large_payload(true);
}
} // namespace
