# Frontend-only facilities, reusable by terminal/CLI and future GUI presentation.
add_library(folio_frontend STATIC
  src/frontend/connection/backend_launcher.cpp
  src/frontend/connection/connection_session.cpp
  src/frontend/connection/backend_connection_handle.cpp
  src/frontend/access/record_loader.cpp
  src/frontend/time/date_time.cpp
  src/process.cpp
  src/tui/logic/navigation/navigation_manager.cpp
  src/tui/pages/browser/browser_query_controller.cpp
  src/tui/pages/browser/explorers/explorer_model.cpp
  src/tui/pages/record_pad/record_pad_page.cpp
  src/tui/pages/record_pad/record_pad_content.cpp
  src/tui/pages/record_pad/record_pad_view.cpp
  src/tui/pages/record_pad/record_metadata.cpp
  src/tui/pages/record_pad/content/log_content.cpp
  src/tui/pages/record_pad/content/document_content.cpp
  src/tui/pages/record_pad/content/todo_content.cpp
  src/tui/pages/record_pad/content/record_text.cpp
  src/tui/components/text_view.cpp
  src/tui/components/drawer.cpp
  src/tui/components/alert.cpp
  src/tui/layouts/column_layout.cpp
  src/tui/layouts/virtual_rows.cpp
  src/tui/components/list_view.cpp
  src/tui/components/loading_status.cpp
  src/tui/shell/tui_shell.cpp
  src/tui/shell/bottom_bar.cpp
  src/tui/pages/browser/top_bar.cpp
  src/tui/pages/browser/explorers/explorer.cpp
  src/tui/pages/browser/explorers/logs_explorer.cpp
  src/tui/pages/browser/explorers/documents_explorer.cpp
  src/tui/pages/browser/explorers/todos_explorer.cpp
  src/tui/pages/browser/browser_page.cpp
  src/tui/theme/color_scheme.cpp
  src/tui/tui.cpp
)
target_include_directories(folio_frontend
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(folio_frontend PUBLIC cxx_std_20)
set_target_properties(folio_frontend PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(folio_frontend PUBLIC folio_shared
  PRIVATE ftxui::component Threads::Threads)

# Shared process dispatcher: the deliberate consumer of both role entry points.
add_executable(folio src/main.cpp)
target_include_directories(folio PRIVATE
  "${PROJECT_SOURCE_DIR}/app/include" "${PROJECT_SOURCE_DIR}/server/include")
target_compile_features(folio PRIVATE cxx_std_20)
set_target_properties(folio PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(folio PRIVATE folio_frontend folio_backend CLI11::CLI11)
if(MINGW)
  target_link_options(folio PRIVATE -municode)
endif()
# Preserve the existing executable location despite the CMake subdirectory.
set_target_properties(folio PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
