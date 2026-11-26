#include "frontend/time/date_time.hpp"
#include <ctime>
#include <iomanip>
#include <sstream>
namespace folio::application::time {
std::optional<std::string> date_text(std::chrono::year_month_day date) {
  if (!date.ok()) return std::nullopt;
  std::ostringstream out;
  out << std::setfill('0') << std::setw(4) << int(date.year()) << '-' << std::setw(2)
      << unsigned(date.month()) << '-' << std::setw(2) << unsigned(date.day());
  return out.str();
}

namespace {
// Use the OS local timezone, including the offset/DST applicable at this instant.
std::optional<std::string> local_text(core::Timestamp timestamp, const char* format) {
  const auto seconds = std::chrono::system_clock::to_time_t(timestamp);
  std::tm local{};
#ifdef _WIN32
  if (localtime_s(&local, &seconds) != 0) return std::nullopt;
#else
  if (localtime_r(&seconds, &local) == nullptr) return std::nullopt;
#endif
  std::ostringstream out;
  out << std::put_time(&local, format);
  if (!out) return std::nullopt;
  return out.str();
}
} // namespace

std::optional<std::string> local_time_text(core::Timestamp timestamp) {
  return local_text(timestamp, "%H:%M");
}

std::optional<std::string> local_timestamp_text(core::Timestamp timestamp) {
  return local_text(timestamp, "%Y-%m-%d %H:%M");
}

} // namespace folio::application::time
