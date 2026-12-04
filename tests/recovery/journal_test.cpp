#include <folio/persistence/persistence.hpp>
#include "recovery/journal.hpp"
#include "codec/journal.hpp"
#include "recovery/internal/journal_test_hooks.hpp"
#include "persistence/internal/filesystem_test_hooks.hpp"
#include <folio/core/types.hpp>
#include <gtest/gtest.h>
#include <sodium.h>
#include <fstream>
#include <future>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
using namespace folio::recovery;
namespace fs = std::filesystem;
namespace recovery = folio::recovery;
namespace persistence = folio::persistence;
namespace io = folio::io;
namespace codec = folio::codec::journal;

template <class T> T value(JournalResult<T> result) {
  if (auto* error = std::get_if<JournalError>(&result)) throw std::runtime_error(error->message);
  return std::get<T>(std::move(result));
}
void ok(JournalStatus result) {
  value(std::move(result));
}
void write(const fs::path& path, std::string_view bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), bytes.size());
  ASSERT_TRUE(out.good());
}
std::string read(const fs::path& path) {
  return std::get<std::string>(io::read_file(path, 16 * 1024 * 1024));
}
#ifndef _WIN32
thread_local int calls = 0, fail_at = 0, crash_at = 0, throw_at = 0;
bool sync_hook(int fd) {
  ++calls;
  if (calls == crash_at) _exit(73);
  if (calls == throw_at) throw std::logic_error("synthetic fatal defect");
  if (calls == fail_at) {
    errno = EIO;
    return false;
  }
  return fsync(fd) == 0;
}
struct Injection {
  persistence::internal::SyncFile prior;
  bool atomic;
  Injection(int failure, bool is_atomic = true, int crash = 0, int fatal = 0) : atomic(is_atomic) {
    calls = 0;
    fail_at = failure;
    crash_at = crash;
    throw_at = fatal;
    prior = atomic ? persistence::internal::set_atomic_sync_for_testing(sync_hook)
                   : persistence::internal::set_lifecycle_sync_for_testing(sync_hook);
  }
  ~Injection() {
    if (atomic)
      persistence::internal::set_atomic_sync_for_testing(prior);
    else
      persistence::internal::set_lifecycle_sync_for_testing(prior);
    fail_at = crash_at = throw_at = 0;
  }
};
#endif
class JournalTest : public testing::Test {
protected:
  fs::path root =
      fs::temp_directory_path() / ("folio-journal-" + folio::core::Id::generate().to_string());
  void SetUp() override {
#ifdef _WIN32
    GTEST_SKIP() << "POSIX directory durability is required";
#endif
    root = fs::weakly_canonical(root);
  }
  ~JournalTest() override {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};
fs::path file(const fs::path& root, const Ticket& ticket) {
  return root / (ticket.identity() + ".ticket");
}
TEST_F(JournalTest, EstablishAccessAppendCloseAndIndependentLifetimes) {
  std::string id;
  {
    auto journal = value(Journal::acquire(root));
    auto ticket = value(journal.open("test.handler.v1", std::string("a\0b", 3)));
    id = ticket.identity();
    ok(ticket.append("second"));
    const auto history = value(ticket.history());
    ASSERT_EQ(history.events.size(), 2);
    EXPECT_EQ(history.events[0].information, std::string("a\0b", 3));
    EXPECT_EQ(history.events[0].dispatch_key, "test.handler.v1");
    EXPECT_EQ(history.events[1].sequence, 1);
    EXPECT_TRUE(history.events[1].dispatch_key.empty());
  }
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.access(id));
  EXPECT_FALSE(value(ticket.history()).closed);
  ok(ticket.close());
  EXPECT_TRUE(value(ticket.history()).closed);
  EXPECT_EQ(std::get<JournalError>(ticket.append("late")).code, JournalErrorCode::Closed);
  EXPECT_EQ(std::get<JournalError>(ticket.close()).code, JournalErrorCode::Closed);
  EXPECT_TRUE(value(value(journal.access(id)).history()).closed);
}
TEST_F(JournalTest, HandlesRetainLeaseAndNeverImplicitlyClose) {
  std::optional<Ticket> ticket;
  {
    auto journal = value(Journal::acquire(root));
    ticket.emplace(value(journal.open("handler", "data")));
  }
  EXPECT_EQ(std::get<JournalError>(Journal::acquire(root)).code, JournalErrorCode::Busy);
  const auto id = ticket->identity();
  ticket.reset();
  auto journal = value(Journal::acquire(root));
  EXPECT_FALSE(value(value(journal.access(id)).history()).closed);
}
TEST_F(JournalTest, UniqueIdentityAndNoOverwrite) {
  auto journal = value(Journal::acquire(root));
  auto a = value(journal.open("handler", "first"));
  auto b = value(journal.open("handler", "second"));
  EXPECT_NE(a.identity(), b.identity());
  const auto before = read(file(root, a));
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::create_file_atomic(file(root, a), "overwrite")));
  EXPECT_EQ(read(file(root, a)), before);
  EXPECT_EQ(value(journal.enumerate()).size(), 2);
  EXPECT_EQ(std::get<JournalError>(journal.enumerate(1)).code, JournalErrorCode::LimitExceeded);
  EXPECT_EQ(std::get<JournalError>(journal.access("../escape")).code,
            JournalErrorCode::InvalidArgument);
}
TEST_F(JournalTest, ConcurrentHandlesShareSequenceAndClosureKnowledge) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  auto other = value(journal.access(ticket.identity()));
  auto a = std::async(std::launch::async, [&] {
    for (int i = 0; i < 10; ++i)
      ok(ticket.append("a"));
  });
  auto b = std::async(std::launch::async, [&] {
    for (int i = 0; i < 10; ++i)
      ok(other.append("b"));
  });
  a.get();
  b.get();
  EXPECT_EQ(value(ticket.history()).events.size(), 21);
  EXPECT_EQ(value(journal.maintain()), 0);
  ok(other.close());
  EXPECT_EQ(std::get<JournalError>(ticket.append("late")).code, JournalErrorCode::Closed);
  EXPECT_EQ(value(journal.maintain(1, 1)), 1);
  EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::NotFound);
  EXPECT_EQ(std::get<JournalError>(other.append("stale")).code, JournalErrorCode::NotFound);
}
TEST_F(JournalTest, BoundedMaintenanceRotatesPastOpenTickets) {
  auto journal = value(Journal::acquire(root));
  auto a = value(journal.open("handler", "a"));
  auto b = value(journal.open("handler", "b"));
  auto observations = value(journal.enumerate());
  auto last = value(journal.access(observations.back().identity));
  ok(last.close());
  std::size_t removed = 0;
  for (int i = 0; i < 4; ++i)
    removed += value(journal.maintain(1, 1));
  EXPECT_EQ(removed, 1);
  EXPECT_EQ(value(journal.enumerate()).size(), 1);
}
TEST_F(JournalTest, PartialObservationRetainsNamespaceUncertaintyAndValidatesNoHistory) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  const auto unknown = root / "unrecognized-information";
  write(unknown, "preserve");
  auto observation = journal.observe_namespace();
  ASSERT_TRUE(observation.uncertainty);
  ASSERT_EQ(observation.tickets.size(), 1u);
  EXPECT_EQ(observation.tickets.front().identity, ticket.identity());
  EXPECT_EQ(read(unknown), "preserve");
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.enumerate()));
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.maintain()));
  EXPECT_FALSE(value(ticket.history()).closed);
  // A named regular file is only an observation, never validated history.
  write(file(root, ticket), "corrupt");
  observation = journal.observe_namespace();
  EXPECT_EQ(observation.tickets.size(), 1u);
  EXPECT_TRUE(std::holds_alternative<JournalError>(ticket.history()));
}
TEST_F(JournalTest, CorruptionAndUnsupportedDataAreRetained) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  const auto path = file(root, ticket);
  const auto original = read(path);
  auto bad = original;
  bad.back() ^= 1;
  write(path, bad);
  EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::Corrupt);
  EXPECT_EQ(read(path), bad);
  bad = original;
  bad[4] = 3;
  write(path, bad);
  EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::Unsupported);
  EXPECT_EQ(read(path), bad);
  write(path, original + "arbitrary garbage");
  EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::Corrupt);
  EXPECT_EQ(read(path), original + "arbitrary garbage");
}
TEST_F(JournalTest, InteriorCorruptionAndPostCloseInformationAreNotSkipped) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  ok(ticket.append("second"));
  ok(ticket.close());
  auto original = read(file(root, ticket));
  auto bad = original;
  bad[original.size() - codec::frame_overhead - 1] ^= 1;
  write(file(root, ticket), bad);
  EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::Corrupt);
  write(file(root, ticket), original + "F");
  EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::Corrupt);
}
TEST_F(JournalTest, IncompleteEstablishmentAndLegacyInformationArePreserved) {
  auto journal = value(Journal::acquire(root));
  const auto id = folio::core::Id::generate().to_string();
  write(root / (id + ".ticket"), "FJTK");
  EXPECT_EQ(value(journal.enumerate()).size(), 1);
  EXPECT_EQ(std::get<JournalError>(journal.access(id)).code, JournalErrorCode::Incomplete);
  EXPECT_EQ(read(root / (id + ".ticket")), "FJTK");
  const auto legacy = folio::core::Id::generate().to_string();
  fs::create_directory(root / legacy);
  EXPECT_EQ(std::get<JournalError>(journal.enumerate()).code, JournalErrorCode::Unsupported);
  EXPECT_EQ(std::get<JournalError>(journal.access(legacy)).code, JournalErrorCode::Unsupported);
  EXPECT_TRUE(fs::is_directory(root / legacy));
}
TEST_F(JournalTest, LimitsUnsafeNamespaceAndSymlinksAreRejected) {
  auto journal = value(Journal::acquire(root));
  EXPECT_EQ(std::get<JournalError>(journal.open("", "x")).code, JournalErrorCode::InvalidArgument);
  EXPECT_EQ(
      std::get<JournalError>(journal.open("key", std::string(codec::max_information + 1, 'x')))
          .code,
      JournalErrorCode::InvalidArgument);
  auto ticket = value(journal.open("key", "x"));
  EXPECT_EQ(
      std::get<JournalError>(ticket.append(std::string(codec::max_information + 1, 'x'))).code,
      JournalErrorCode::LimitExceeded);
  const auto alias = folio::core::Id::generate().to_string();
  fs::create_symlink(file(root, ticket), root / (alias + ".ticket"));
  EXPECT_EQ(std::get<JournalError>(journal.access(alias)).code, JournalErrorCode::Corrupt);
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.enumerate()));
}
TEST_F(JournalTest, CodecValidatesSequenceLifecycleAndHeaderLengths) {
  const auto id = folio::core::Id::generate().to_string();
  const auto header = value(codec::header(id, "handler"));
  const auto open = value(codec::encode({id, 0, EventKind::Open, "handler", "initial"}));
  const auto gap = value(codec::encode({id, 2, EventKind::Append, {}, "x"}));
  EXPECT_EQ(std::get<JournalError>(codec::prefix(header + open + gap, id)).code,
            JournalErrorCode::Corrupt);
  EXPECT_EQ(std::get<JournalError>(codec::prefix(header, id)).code, JournalErrorCode::Incomplete);
  EXPECT_EQ(
      std::get<JournalError>(codec::prefix(header + open, folio::core::Id::generate().to_string()))
          .code,
      JournalErrorCode::Corrupt);
  EXPECT_TRUE(std::holds_alternative<JournalError>(
      codec::encode({id, 1, EventKind::Close, {}, "unexpected"})));
}
#ifndef _WIN32
thread_local std::size_t partial_bytes = 0, reads = 0, writes = 0;
std::error_code partial_write(io::FileHandle& handle, std::string_view bytes) {
  auto count = std::min(partial_bytes, bytes.size());
  auto error = handle.write(std::as_bytes(std::span(bytes.data(), count)));
  return error ? error : std::make_error_code(std::errc::io_error);
}
std::error_code counted_write(io::FileHandle& handle, std::string_view bytes) {
  ++writes;
  return handle.write(std::as_bytes(std::span(bytes.data(), bytes.size())));
}
void counted_read() {
  ++reads;
}
struct Hooks {
  recovery::internal::JournalHooks prior;
  explicit Hooks(recovery::internal::JournalHooks hooks)
      : prior(recovery::internal::set_journal_hooks_for_testing(hooks)) {}
  ~Hooks() { recovery::internal::set_journal_hooks_for_testing(prior); }
};
TEST_F(JournalTest, EveryShortFrameBoundaryReconcilesWithoutLogicalEffect) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "protected"));
  const auto baseline = read(file(root, ticket));
  const auto frame = value(codec::encode({ticket.identity(), 1, EventKind::Append, {}, "payload"}));
  for (std::size_t cut = 0; cut < frame.size(); ++cut) {
    SCOPED_TRACE(cut);
    {
      partial_bytes = cut;
      Hooks hooks{{partial_write}};
      EXPECT_TRUE(std::holds_alternative<JournalError>(ticket.append("payload")));
    }
    const auto history = value(ticket.history());
    EXPECT_EQ(history.events.size(), 1);
    EXPECT_EQ(read(file(root, ticket)), baseline);
  }
  ok(ticket.append("subsequent"));
  EXPECT_EQ(value(ticket.history()).events.size(), 2);
}
TEST_F(JournalTest, PartialCloseDoesNotCloseAndCompleteUnconfirmedCloseDoes) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  {
    partial_bytes = codec::frame_overhead - 1;
    Hooks hooks{{partial_write}};
    EXPECT_TRUE(std::holds_alternative<JournalError>(ticket.close()));
  }
  EXPECT_FALSE(value(ticket.history()).closed);
  {
    Injection injection(1, false);
    auto result = ticket.close();
    EXPECT_EQ(std::get<JournalError>(result).evidence.persistence, Persistence::Published);
  }
  EXPECT_TRUE(value(ticket.history()).closed);
}
TEST_F(JournalTest, CompleteUnconfirmedAppendRetainedAndDurabilityFailureBlocksProgress) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  {
    Injection injection(1, false);
    auto result = ticket.append("complete");
    EXPECT_EQ(std::get<JournalError>(result).evidence.persistence, Persistence::Published);
  }
  {
    Injection injection(1, false);
    EXPECT_TRUE(std::holds_alternative<JournalError>(ticket.append("blocked")));
  }
  EXPECT_EQ(value(ticket.history()).events.size(), 2);
  ok(ticket.append("after confirmation"));
  EXPECT_EQ(value(ticket.history()).events.size(), 3);
}
std::error_code interrupted_truncate(io::FileHandle& handle, std::uint64_t length) {
  auto error = handle.truncate(length);
  return error ? error : std::make_error_code(std::errc::io_error);
}
TEST_F(JournalTest, RepeatedTruncationAndSyncFailuresPreserveValidPrefix) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "protected"));
  auto baseline = read(file(root, ticket));
  for (int attempt = 0; attempt < 3; ++attempt) {
    {
      partial_bytes = 20;
      Hooks hooks{{partial_write}};
      (void)ticket.append("partial");
    }
    {
      Hooks hooks{{nullptr, interrupted_truncate}};
      EXPECT_TRUE(std::holds_alternative<JournalError>(ticket.history()));
    }
    EXPECT_EQ(read(file(root, ticket)), baseline);
    {
      Injection injection(1, false);
      EXPECT_TRUE(std::holds_alternative<JournalError>(ticket.append("blocked")));
    }
    EXPECT_EQ(read(file(root, ticket)), baseline);
    EXPECT_EQ(value(ticket.history()).events.size(), 1);
  }
  ok(ticket.append("final"));
}
TEST_F(JournalTest, AmbiguousTailAndChecksumMismatchNeverTruncate) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "protected"));
  const auto baseline = read(file(root, ticket));
  auto frame = value(codec::encode({ticket.identity(), 1, EventKind::Append, {}, "payload"}));
  for (auto index : {std::size_t{0}, std::size_t{4}, std::size_t{17}, frame.size() - 1}) {
    auto bad = frame;
    bad[index] ^= 1;
    write(file(root, ticket), baseline + bad);
    EXPECT_EQ(std::get<JournalError>(ticket.history()).code, JournalErrorCode::Corrupt);
    EXPECT_EQ(read(file(root, ticket)), baseline + bad);
  }
}
TEST_F(JournalTest, NormalAppendsDoNotReadPreviousHistoryAndUseOneSync) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  auto other = value(journal.access(ticket.identity()));
  reads = writes = 0;
  {
    Hooks hooks{{counted_write, nullptr, counted_read}};
    Injection injection(0, false);
    for (int i = 0; i < 100; ++i)
      ok((i % 2 ? ticket : other).append("x"));
    EXPECT_EQ(calls, 100);
    EXPECT_EQ(reads, 0);
    EXPECT_EQ(writes, 100);
  }
  EXPECT_EQ(std::distance(fs::directory_iterator(root), fs::directory_iterator{}), 1);
  const auto history = value(ticket.history());
  EXPECT_EQ(history.events.size(), 101);
  EXPECT_EQ(fs::file_size(file(root, ticket)),
            46 + 7 + 32 + codec::frame_overhead + 7 + 100 * (codec::frame_overhead + 1));
}
TEST_F(JournalTest, FailedOpenKeepsDiscoverableEvidenceAndCleansOnlyPublishedStagingAlias) {
  auto journal = value(Journal::acquire(root));
  JournalResult<Ticket> result = journal.open("handler", "baseline");
  {
    Injection injection(3);
    result = journal.open("handler", "interrupted");
  }
  const auto error = std::get<JournalError>(result);
  EXPECT_EQ(error.evidence.persistence, Persistence::Published);
  auto ticket = value(journal.access(error.evidence.ticket_id));
  EXPECT_EQ(value(ticket.history()).events[0].information, "interrupted");
  EXPECT_EQ(value(journal.enumerate()).size(), 2);
}
TEST_F(JournalTest, UnpublishedOpenStagingIsPreservedAndBlocksEnumeration) {
  auto journal = value(Journal::acquire(root));
  const auto orphan = root / ("." + folio::core::Id::generate().to_string() + ".ticket.tmp-" +
                              folio::core::Id::generate().to_string());
  write(orphan, "unpublished");
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.enumerate()));
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.open("handler", "blocked")));
  EXPECT_EQ(read(orphan), "unpublished");
}
TEST_F(JournalTest, FatalAppendPreservesOriginalExceptionAndInvalidatesKnowledge) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  try {
    Injection injection(0, false, 0, 1);
    (void)ticket.append("visible");
    FAIL();
  } catch (const JournalFatal& fatal) {
    EXPECT_EQ(fatal.evidence.ticket_id, ticket.identity());
    EXPECT_EQ(fatal.evidence.persistence, Persistence::Published);
    EXPECT_THROW(std::rethrow_exception(fatal.cause), std::logic_error);
  }
  EXPECT_EQ(value(ticket.history()).events.size(), 2);
}
TEST_F(JournalTest, UncertainRemovalInvalidatesSurvivingHandlesAndPreservesOpenWork) {
  auto journal = value(Journal::acquire(root));
  auto a = value(journal.open("handler", "a"));
  auto b = value(journal.open("handler", "b"));
  auto observations = value(journal.enumerate());
  auto closed = value(journal.access(observations[0].identity));
  auto open = value(journal.access(observations[1].identity));
  ok(closed.close());
  {
    Injection injection(4, false);
    EXPECT_TRUE(std::holds_alternative<JournalError>(journal.maintain(1, 1)));
  }
  auto first = value(journal.enumerate());
  EXPECT_EQ(first.size(), 1);
  auto stale = value(journal.access(observations[1].identity));
  EXPECT_EQ(std::get<JournalError>(journal.access(observations[0].identity)).code,
            JournalErrorCode::NotFound);
  EXPECT_FALSE(value(stale.history()).closed);
  EXPECT_EQ(value(journal.maintain()), 0);
  EXPECT_EQ(std::get<JournalError>(closed.append("stale")).code, JournalErrorCode::NotFound);
}
TEST_F(JournalTest, ProcessInterruptedAppendAndCloseReconstructCompleteFrames) {
  for (int operation = 0; operation < 2; ++operation) {
    const auto sub = root / std::to_string(operation);
    std::string id;
    {
      auto journal = value(Journal::acquire(sub));
      auto ticket = value(journal.open("handler", "initial"));
      id = ticket.identity();
    }
    auto child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      auto journal = value(Journal::acquire(sub));
      auto ticket = value(journal.access(id));
      Injection injection(0, false, 1);
      if (operation)
        (void)ticket.close();
      else
        (void)ticket.append("visible");
      _exit(74);
    }
    int status;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 73);
    auto journal = value(Journal::acquire(sub));
    auto history = value(value(journal.access(id)).history());
    EXPECT_EQ(history.events.size(), 2);
    EXPECT_EQ(history.closed, operation == 1);
  }
}
TEST_F(JournalTest, InterruptedReclamationLeavesAbsentOrIntactClosedFile) {
  std::string id;
  {
    auto journal = value(Journal::acquire(root));
    auto ticket = value(journal.open("handler", "data"));
    id = ticket.identity();
    ok(ticket.close());
  }
  auto child = fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    auto journal = value(Journal::acquire(root));
    Injection injection(0, false, 4);
    (void)journal.maintain();
    _exit(74);
  }
  int status;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 73);
  auto journal = value(Journal::acquire(root));
  EXPECT_TRUE(value(journal.enumerate()).empty());
  EXPECT_EQ(value(journal.maintain()), 0);
  EXPECT_EQ(std::get<JournalError>(journal.access(id)).code, JournalErrorCode::NotFound);
}
std::error_code crash_partial(io::FileHandle& handle, std::string_view bytes) {
  auto error = handle.write(std::as_bytes(std::span(bytes.data(), std::size_t{25})));
  if (error) _exit(75);
  _exit(73);
}
std::error_code crash_truncate(io::FileHandle& handle, std::uint64_t length) {
  if (handle.truncate(length)) _exit(75);
  _exit(73);
}
TEST_F(JournalTest, ProcessInterruptedPartialWriteAndTruncationPreservePrefix) {
  std::string id, baseline;
  {
    auto journal = value(Journal::acquire(root));
    auto ticket = value(journal.open("handler", "protected"));
    id = ticket.identity();
    baseline = read(file(root, ticket));
  }
  for (int stage = 0; stage < 2; ++stage) {
    auto child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      auto journal = value(Journal::acquire(root));
      if (stage == 0) {
        auto ticket = value(journal.access(id));
        Hooks hooks{{crash_partial}};
        (void)ticket.append("payload");
      } else {
        Hooks hooks{{nullptr, crash_truncate}};
        (void)journal.access(id);
      }
      _exit(74);
    }
    int status;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 73);
  }
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.access(id));
  EXPECT_EQ(read(file(root, ticket)), baseline);
  EXPECT_EQ(value(ticket.history()).events.size(), 1);
  ok(ticket.append("continued"));
}
TEST_F(JournalTest, ProcessInterruptedOpenPublicationRetainsCompleteTicket) {
  auto child = fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    auto journal = value(Journal::acquire(root));
    Injection injection(0, true, 3);
    (void)journal.open("handler", "initial");
    _exit(74);
  }
  int status;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 73);
  // The retained staging alias is not silently skipped by discovery. Access via
  // the published identity confirms durability and removes only that hard link.
  std::string id;
  for (const auto& item : fs::directory_iterator(root))
    if (item.path().extension() == ".ticket") id = item.path().stem().string();
  ASSERT_FALSE(id.empty());
  auto journal = value(Journal::acquire(root));
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.enumerate()));
  auto ticket = value(journal.access(id));
  EXPECT_EQ(value(ticket.history()).events.size(), 1);
  EXPECT_EQ(value(journal.enumerate()).size(), 1);
}
TEST_F(JournalTest, FatalMaintenanceKeepsRemovalEvidenceAndOriginalCause) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  ok(ticket.close());
  try {
    Injection injection(0, false, 0, 4);
    (void)journal.maintain();
    FAIL();
  } catch (const JournalFatal& fatal) {
    EXPECT_EQ(fatal.evidence.ticket_id, ticket.identity());
    EXPECT_THROW(std::rethrow_exception(fatal.cause), std::logic_error);
  }
  EXPECT_TRUE(value(journal.enumerate()).empty());
  EXPECT_EQ(std::get<JournalError>(ticket.append("stale")).code, JournalErrorCode::NotFound);
  EXPECT_EQ(value(journal.maintain()), 0);
}
TEST_F(JournalTest, EventBoundReservesDurableClosure) {
  auto journal = value(Journal::acquire(root));
  auto ticket = value(journal.open("handler", "initial"));
  for (int i = 1; i < 4095; ++i)
    ok(ticket.append(""));
  EXPECT_EQ(std::get<JournalError>(ticket.append("excess")).code, JournalErrorCode::LimitExceeded);
  ok(ticket.close());
  auto history = value(ticket.history());
  EXPECT_EQ(history.events.size(), 4096);
  EXPECT_TRUE(history.closed);
}
#endif
} // namespace

TEST_F(JournalTest, ExplicitOpenReconciliationPromotesCompleteStagingWithoutOverwrite) {
  auto journal = value(Journal::acquire(root));
  const auto id = folio::core::Id::generate().to_string();
  const auto stage = root / ("." + id + ".ticket.tmp-" + folio::core::Id::generate().to_string());
  auto bytes = value(codec::header(id, "move-test")) +
               value(codec::encode({id, 0, EventKind::Open, "move-test", "protected context"}));
  write(stage, bytes);
  EXPECT_TRUE(std::holds_alternative<JournalError>(journal.enumerate()));
  ok(journal.reconcile_open());
  EXPECT_FALSE(fs::exists(stage));
  auto ticket = value(journal.access(id));
  EXPECT_EQ(value(ticket.history()).events.front().information, "protected context");
  EXPECT_FALSE(value(ticket.history()).closed);
}
TEST_F(JournalTest, ExplicitOpenReconciliationDiscardsOnlyRecognizableIncompleteStages) {
  auto journal = value(Journal::acquire(root));
  const auto id = folio::core::Id::generate().to_string();
  const auto stage = root / ("." + id + ".ticket.tmp-" + folio::core::Id::generate().to_string());
  auto bytes = value(codec::header(id, "move-test")) +
               value(codec::encode({id, 0, EventKind::Open, "move-test", "protected context"}));
  for (const auto length : {std::size_t{0}, std::size_t{4}, std::size_t{43}, bytes.size() - 1}) {
    write(stage, bytes.substr(0, length));
    ok(journal.reconcile_open());
    EXPECT_FALSE(fs::exists(stage));
    EXPECT_TRUE(value(journal.enumerate()).empty());
  }
  bytes.back() ^= 1;
  write(stage, bytes);
  EXPECT_EQ(std::get<JournalError>(journal.reconcile_open()).code, JournalErrorCode::Corrupt);
  EXPECT_EQ(read(stage), bytes);
  EXPECT_FALSE(fs::exists(root / (id + ".ticket")));
}
