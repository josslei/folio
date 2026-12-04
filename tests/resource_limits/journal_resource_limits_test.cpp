#include "recovery/journal.hpp"
#include <folio/core/types.hpp>
#include <gtest/gtest.h>

namespace {
using namespace folio::recovery;
namespace fs = std::filesystem;
TEST(JournalResourceLimitsTest, EncodedByteBudgetReservesClosureAndNeverDropsHistory) {
#ifdef _WIN32
  GTEST_SKIP() << "Journal directory durability unavailable";
#endif
  auto root =
      fs::weakly_canonical(fs::temp_directory_path() /
                           ("folio-journal-bound-" + folio::core::Id::generate().to_string()));
  struct Cleanup {
    fs::path root;
    ~Cleanup() {
      std::error_code ec;
      fs::remove_all(root, ec);
    }
  } cleanup{root};
  auto acquired = Journal::acquire(root);
  ASSERT_TRUE(std::holds_alternative<Journal>(acquired));
  auto& journal = std::get<Journal>(acquired);
  auto opened = journal.open("handler", "");
  ASSERT_TRUE(std::holds_alternative<Ticket>(opened));
  auto& ticket = std::get<Ticket>(opened);
  const std::string payload(1024 * 1024, 'x');
  for (int i = 0; i < 15; ++i)
    ASSERT_TRUE(std::holds_alternative<std::monostate>(ticket.append(payload)));
  const auto path = root / (ticket.identity() + ".ticket");
  const auto before = fs::file_size(path);
  EXPECT_EQ(std::get<JournalError>(ticket.append(payload)).code, JournalErrorCode::LimitExceeded);
  EXPECT_EQ(fs::file_size(path), before);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(ticket.close()));
  EXPECT_LE(fs::file_size(path), 16 * 1024 * 1024);
  auto loaded = ticket.history();
  ASSERT_TRUE(std::holds_alternative<TicketHistory>(loaded));
  const auto& history = std::get<TicketHistory>(loaded);
  EXPECT_TRUE(history.closed);
  ASSERT_EQ(history.events.size(), 17);
  for (std::size_t i = 1; i < 16; ++i)
    EXPECT_EQ(history.events[i].information, payload);
}
} // namespace
