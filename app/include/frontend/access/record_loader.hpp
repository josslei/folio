#pragma once
#include "frontend/access/record_ref.hpp"
#include <folio/application/error.hpp>
#include <folio/core/log.hpp>
#include <folio/core/document.hpp>
#include <folio/core/todo.hpp>
#include <functional>
#include <variant>
namespace folio::application {
class BackendConnectionHandle;
using RecordSnapshot =
    std::variant<core::Log::Snapshot, core::Document::Snapshot, core::Todo::Snapshot>;
using RecordLoadResult = AccessResult<Annotated<RecordSnapshot>>;
using RecordLoadCallback = std::function<void(RecordLoadResult)>;
/// Submit one typed Record Load through the Frontend connection. Main-thread only.
/// False means busy/stopped: no callback runs and no retry is retained here.
/// On acceptance, completion runs during backend.process_completion(), with the
/// original warnings/error. Caller owns callback lifetime and result applicability.
/// No selected Record, snapshot cache, invalidation policy or UI state is retained.
/// Invalid RecordType throws std::invalid_argument without submitting work.
bool load_record(BackendConnectionHandle& backend, RecordRef record, RecordLoadCallback completed);
} // namespace folio::application
