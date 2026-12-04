# Backend-only implementation. Only its narrow execution entry point is exported.
add_library(folio_backend STATIC
  src/recovery/system.cpp
  src/execution/journal_instructions.cpp
  src/recovery/journal.cpp
  src/codec/journal.cpp
  src/codec/move_recovery.cpp
  src/codec/record_write_recovery.cpp
  src/backend.cpp
  src/storage/catalog_maintenance.cpp
  src/operations/access_instructions.cpp
  src/operations/write_instructions.cpp
  src/operations/move_instructions.cpp
  src/operations/mutation_errors.cpp
  src/operations/edit_locks.cpp
  src/operations/catalog_instructions.cpp
  src/operations/record_processes.cpp
  src/operations/record_write_recovery.cpp
  src/execution/execution_pool.cpp
  src/execution/request_coordinator.cpp
  src/runtime/fatal_error_reporter.cpp
  src/runtime/backend_state_machine.cpp
  src/runtime/backend_states.cpp
  src/runtime/repository_ownership.cpp
  src/ipc/ipc_server.cpp
  src/storage/catalog_coordinator.cpp
  src/storage/codec.cpp
  src/storage/common.cpp
  src/storage/index_codec.cpp
  src/storage/metadata_catalog.cpp
  src/storage/normal_repository.cpp
)
target_include_directories(folio_backend
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(folio_backend PUBLIC cxx_std_20)
set_target_properties(folio_backend PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(folio_backend PUBLIC folio_shared
  PRIVATE folio_sodium immer tomlplusplus::tomlplusplus msgpack-cxx Threads::Threads)
