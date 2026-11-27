#include "frontend/access/record_loader.hpp"
#include "frontend/connection/backend_connection_handle.hpp"
#include <stdexcept>
#include <utility>
namespace folio::application {
namespace {
template <class Snapshot> auto adapt(RecordLoadCallback completed) {
  return [completed = std::move(completed)](AccessResult<Annotated<Snapshot>> result) {
    if (auto* error = std::get_if<ApplicationError>(&result)) {
      completed(std::move(*error));
      return;
    }
    auto value = std::get<Annotated<Snapshot>>(std::move(result));
    completed(Annotated<RecordSnapshot>{std::move(value.value), std::move(value.annotation),
                                        value.revision});
  };
}
} // namespace
bool load_record(BackendConnectionHandle& backend, RecordRef record, RecordLoadCallback completed) {
  switch (record.type) {
  case core::RecordType::Log:
    return backend.load_log(record.id, adapt<core::Log::Snapshot>(std::move(completed)));
  case core::RecordType::Document:
    return backend.load_document(record.id, adapt<core::Document::Snapshot>(std::move(completed)));
  case core::RecordType::Todo:
    return backend.load_todo(record.id, adapt<core::Todo::Snapshot>(std::move(completed)));
  }
  throw std::invalid_argument("Invalid Record type");
}
} // namespace folio::application
