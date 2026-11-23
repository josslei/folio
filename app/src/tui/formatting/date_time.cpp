#include "tui/formatting/date_time.hpp"
#include <ctime>
#include <iomanip>
#include <sstream>
namespace folio::tui::formatting {
std::string date_text(std::chrono::year_month_day date) {
  if (!date.ok()) return "—";
  std::ostringstream out;
  out << std::setfill('0') << std::setw(4) << int(date.year()) << '-' << std::setw(2)
      << unsigned(date.month()) << '-' << std::setw(2) << unsigned(date.day());
  return out.str();
}

namespace {
// Use the OS local timezone, including the offset/DST applicable at this instant.
std::string local_timestamp_text(core::Timestamp timestamp, const char* format) {
  const auto seconds = std::chrono::system_clock::to_time_t(timestamp);
  std::tm local{};
#ifdef _WIN32
  if (localtime_s(&local, &seconds) != 0) return "—";
#else
  if (localtime_r(&seconds, &local) == nullptr) return "—";
#endif
  std::ostringstream out;
  out << std::put_time(&local, format);
  return out.str();
}
} // namespace

std::string time_text(core::Timestamp timestamp) {
  return local_timestamp_text(timestamp, "%H:%M");
}

std::string timestamp_text(const core::TimestampContext& value) {
  return local_timestamp_text(value.timestamp, "%Y-%m-%d %H:%M");
}

} // namespace folio::tui::formatting
