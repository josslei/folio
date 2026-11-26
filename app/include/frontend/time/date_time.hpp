#pragma once
#include <folio/core/types.hpp>
#include <optional>
#include <string>
namespace folio::application::time {
/// Calendar date as YYYY-MM-DD, or no value for an invalid date. No timezone conversion.
std::optional<std::string> date_text(std::chrono::year_month_day date);
/// OS-local HH:MM at the supplied instant, or no value when conversion fails.
/// Uses the offset/DST applicable at that instant; UI chooses the failure placeholder.
std::optional<std::string> local_time_text(core::Timestamp timestamp);
/// OS-local YYYY-MM-DD HH:MM, with the same conversion/failure contract.
/// These helpers do not interpret stored TimestampContext timezone/location fields.
/// User-selected timezone policy remains deferred; see TIME-01 in the Frontend plan.
std::optional<std::string> local_timestamp_text(core::Timestamp timestamp);
} // namespace folio::application::time
