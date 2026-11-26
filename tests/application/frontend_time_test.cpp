#include "frontend/time/date_time.hpp"
#include <gtest/gtest.h>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <stdexcept>
#include <string>
namespace {
// CTest runs each discovered test in its own process. Keep the process-local
// timezone deterministic and restore it before leaving the test.
class ScopedTimezone {
public:
  explicit ScopedTimezone(const char* zone) {
    if (const auto* previous = std::getenv("TZ")) previous_ = previous;
#ifdef _WIN32
    if (_putenv_s("TZ", zone) != 0) throw std::runtime_error("Unable to set test timezone");
    _tzset();
#else
    if (setenv("TZ", zone, 1) != 0) throw std::runtime_error("Unable to set test timezone");
    tzset();
#endif
  }
  ~ScopedTimezone() {
#ifdef _WIN32
    _putenv_s("TZ", previous_ ? previous_->c_str() : "");
    _tzset();
#else
    if (previous_)
      setenv("TZ", previous_->c_str(), 1);
    else
      unsetenv("TZ");
    tzset();
#endif
  }

private:
  std::optional<std::string> previous_;
};
} // namespace

TEST(FrontendTimeTest, CalendarDatesAreValidatedWithoutChoosingUiPlaceholders) {
  using namespace std::chrono;
  namespace time = folio::application::time;
  EXPECT_EQ(time::date_text(year{2024} / 2 / 29), "2024-02-29");
  EXPECT_EQ(time::date_text(year{2026} / 1 / 5), "2026-01-05");
  EXPECT_FALSE(time::date_text(year{2026} / 2 / 29));
  EXPECT_FALSE(time::date_text(year{2026} / 13 / 1));
}

TEST(FrontendTimeTest, LocalTimeConversionHasExplicitMinutePrecision) {
  ScopedTimezone timezone("UTC0");
  const folio::core::Timestamp instant{std::chrono::seconds{45296}};
  EXPECT_EQ(folio::application::time::local_time_text(instant), "12:34");
  EXPECT_EQ(folio::application::time::local_timestamp_text(instant), "1970-01-01 12:34");
}

#ifndef _WIN32
TEST(FrontendTimeTest, OsTimezoneAppliesToInstantsWithoutShiftingCalendarDates) {
  ScopedTimezone timezone("UTC-8"); // POSIX TZ spelling for UTC+08:00.
  const folio::core::Timestamp instant{std::chrono::seconds{0}};
  EXPECT_EQ(folio::application::time::local_time_text(instant), "08:00");
  EXPECT_EQ(folio::application::time::local_timestamp_text(instant), "1970-01-01 08:00");
  EXPECT_EQ(folio::application::time::date_text(std::chrono::year{1970} / 1 / 1), "1970-01-01");
}
#endif
