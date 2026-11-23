#pragma once
#include <folio/core/types.hpp>
#include <string>
namespace folio::tui::formatting {
/// ISO date text, or an em dash for an invalid date.
std::string date_text(std::chrono::year_month_day date);
/// Time/date-time presentation uses the OS local timezone at the supplied instant.
std::string time_text(core::Timestamp timestamp);
std::string timestamp_text(const core::TimestampContext& value);
} // namespace folio::tui::formatting
