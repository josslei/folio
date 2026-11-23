#include <ftxui/dom/node.hpp>
#include "tui/logic/state/state_preservable.hpp"
#include <ftxui/screen/screen.hpp>
#include "tui/pages/browser/explorers/logs_explorer.hpp"
#include "tui/pages/browser/explorers/memos_explorer.hpp"
#include "tui/pages/browser/explorers/todos_explorer.hpp"
#include "tui/pages/browser/top_bar.hpp"
#include "tui/pages/browser/browser_page.hpp"
#include "tui/shell/tui_shell.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/mouse.hpp>
#include "tui/logic/browser/browser_query_controller.hpp"
#include "frontend/runtime/backend_connection_handle.hpp"
#include <future>
#include "push_fixture.hpp"
#include "blocking_frontend.hpp"
#include "frontend/runtime/connection_session.hpp"
#include "process.hpp"
#include <folio/ipc/application_codec.hpp>
#include <folio/ipc/message_transport.hpp>
#include <algorithm>
#include <array>
#include "storage/normal_repository.hpp"
#include <gtest/gtest.h>
#include <fstream>
#include <thread>
#ifndef _WIN32
#include <signal.h>
#else
#define NOMINMAX
#include <windows.h>
#endif

namespace {
namespace app = folio::application;
namespace ipc = app::internal;
namespace core = folio::core;
namespace storage = core::storage;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

class MetadataAccessIntegration : public testing::Test {
protected:
#ifdef __APPLE__
  fs::path base =
      fs::path("/private/tmp") / ("fread-" + core::Id::generate().to_string().substr(0, 8));
#else
  fs::path base =
      fs::temp_directory_path() / ("fread-" + core::Id::generate().to_string().substr(0, 8));
#endif
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  storage::StoragePaths paths{base / "normal",
                              base / "vault",
                              {base / "config", base / "data", base / "state", base / "cache",
                               base / "logs", base / "runtime"}};
  storage::NormalRepository repository{paths.normal_root};
  core::Memo memo{"Long memo", std::string(80 * 1024, 'x'), time};
  struct Child {
    std::uint64_t pid;
    fs::path result;
  };
  std::vector<Child> children;
  bool all_exited() const {
    return std::all_of(children.begin(), children.end(),
                       [](const Child& child) { return fs::exists(child.result); });
  }
  template <class F> bool until(F predicate) {
    auto deadline = std::chrono::steady_clock::now() + 8s;
    while (std::chrono::steady_clock::now() < deadline) {
      if (predicate()) return true;
      std::this_thread::sleep_for(5ms);
    }
    return false;
  }
  void SetUp() override {
    fs::create_directories(paths.normal_root);
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_memo(memo.snapshot())));
  }
  void TearDown() override {
    for (const auto& child : children) {
      if (until([&] { return fs::exists(child.result); })) continue;
#ifndef _WIN32
      kill(static_cast<pid_t>(child.pid), SIGKILL);
#else
      auto handle =
          OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, static_cast<DWORD>(child.pid));
      if (handle) {
        TerminateProcess(handle, 9);
        WaitForSingleObject(handle, 5000);
        CloseHandle(handle);
      }
#endif
      ADD_FAILURE() << "Backend candidate failed orderly shutdown: " << child.pid;
    }
    std::error_code ignored;
    fs::remove_all(base, ignored);
  }
  bool send_bytes(ipc::IpcStream& stream, std::string_view bytes) {
    std::size_t offset = 0;
    return until([&] {
      auto sent =
          stream.write(std::as_bytes(std::span(bytes.data(), bytes.size())).subspan(offset));
      if (std::holds_alternative<ipc::IpcError>(sent)) return false;
      offset += std::get<std::size_t>(sent);
      return offset == bytes.size();
    });
  }
  bool send(ipc::IpcStream& stream, const ipc::Message& message) {
    return send_bytes(stream, ipc::encode_message(message));
  }
  std::optional<ipc::Message> receive(ipc::IpcStream& stream) {
    ipc::MessageTransport transport;
    auto received = ipc::receive_message(stream, transport, std::chrono::steady_clock::now() + 8s);
    if (auto* message = std::get_if<ipc::Message>(&received)) return std::move(*message);
    return std::nullopt;
  }
  std::vector<std::unique_ptr<folio::test::PushPeer>> push_receivers;
  ipc::IpcStream raw_connection() {
    auto settings = std::get<ipc::ConnectionSettings>(ipc::connection_settings(paths));
    auto connected = ipc::IpcStream::connect(settings.endpoint);
    if (!std::holds_alternative<ipc::IpcStream>(connected))
      throw std::runtime_error("Raw connection failed");
    auto stream = std::get<ipc::IpcStream>(std::move(connected));
    if (!send(stream,
              {ipc::MessageKind::Hello, ipc::payload_bytes(std::get<std::string>(ipc::codec::encode(
                                            ipc::HelloPayload{ipc::RequestHello{}})))}))
      throw std::runtime_error("Hello failed");
    auto ready = receive(stream);
    if (!ready || ready->kind != ipc::MessageKind::Ready) throw std::runtime_error("Ready failed");
    push_receivers.push_back(folio::test::pair_push(settings, *ready));
    return stream;
  }
  std::unique_ptr<app::ConnectionSession> connect() {
    auto connection = app::connect_or_start_backend(
        std::get<ipc::ConnectionSettings>(ipc::connection_settings(paths)),
        [&] {
          // Startup can launch multiple candidates. Each must report separately:
          // an AlreadyOwned loser exiting does not mean the active Backend ended.
          const auto result_file = base / ("exited-" + std::to_string(children.size()));
          auto launched = ipc::launch_process(FOLIO_BACKEND_CHILD, {"backend", base, result_file});
          if (auto* process = std::get_if<app::LaunchedProcess>(&launched))
            children.push_back({process->id, result_file});
          return launched;
        },
        8s);
    if (!std::holds_alternative<std::unique_ptr<app::ConnectionSession>>(connection))
      throw std::runtime_error(std::get<ipc::IpcError>(connection).message);
    return std::get<std::unique_ptr<app::ConnectionSession>>(std::move(connection));
  }
};

TEST_F(MetadataAccessIntegration, OneBrowseOperationHandlesRootsAndUserDirectories) {
  core::Directory directory{core::DirectoryKind::Memo, "Projects"};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(directory.kind(), directory.snapshot())));
  core::Memo member{"Member", "body", time};
  member.set_directory_id(directory.id(), time);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_memo(member.snapshot())));

  auto connection_session = connect();
  folio::test::BlockingFrontend connection(connection_session);
  auto root = connection.browse(core::RecordType::Memo);
  ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(root));
  const auto& root_contents = std::get<app::Annotated<app::BrowseResult>>(root).value;
  ASSERT_EQ(root_contents.records.size(), 1u);
  ASSERT_EQ(root_contents.directories.size(), 1u);
  EXPECT_EQ(std::get<core::MemoMetadata>(root_contents.records[0]).id, memo.id());
  EXPECT_EQ(root_contents.directories[0].id, directory.id());

  auto nested = connection.browse(directory.id(), {app::MetadataSort::Title, true});
  ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(nested));
  const auto& contents = std::get<app::Annotated<app::BrowseResult>>(nested).value;
  ASSERT_EQ(contents.records.size(), 1u);
  EXPECT_EQ(std::get<core::MemoMetadata>(contents.records[0]).id, member.id());
  EXPECT_TRUE(contents.directories.empty());

  auto logs = connection.browse(core::RecordType::Log);
  ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(logs));
  EXPECT_TRUE(std::get<app::Annotated<app::BrowseResult>>(logs).value.directories.empty());
  auto missing = connection.browse(core::Id::generate());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(missing));
  EXPECT_EQ(std::get<app::ApplicationError>(missing).reason, app::ErrorReason::NotFound);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.ping()));
}

TEST_F(MetadataAccessIntegration, LargeContentAndMetadataMessagesAllowTwoPeersAndSubsequentPing) {
  // A large metadata string exercises partial transfers of one complete message.
  // No arbitrary bulk fixture or whole-repository scan is needed at runtime.
  auto changed = memo.snapshot();
  changed.title = std::string(70 * 1024, 'm');
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.update_memo(changed)));
  {
    auto first_session = connect();
    folio::test::BlockingFrontend first(first_session);
    auto second_result = app::ConnectionSession::connect(
        std::get<ipc::ConnectionSettings>(ipc::connection_settings(paths)));
    ASSERT_TRUE(std::holds_alternative<std::unique_ptr<app::ConnectionSession>>(second_result));
    folio::test::BlockingFrontend second(
        std::get<std::unique_ptr<app::ConnectionSession>>(second_result));
    auto loaded = first.load_memo(memo.id());
    ASSERT_TRUE(
        std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(loaded));
    EXPECT_EQ(std::get<folio::application::Annotated<core::Memo::Snapshot>>(loaded).value.content,
              memo.content());
    EXPECT_EQ(std::get<folio::application::Annotated<core::Memo::Snapshot>>(loaded).value.title,
              changed.title);
    auto metadata = second.query_records();
    ASSERT_TRUE(
        std::holds_alternative<app::Annotated<std::vector<core::RecordMetadata>>>(metadata));
    const auto& records =
        std::get<app::Annotated<std::vector<core::RecordMetadata>>>(metadata).value;
    ASSERT_EQ(records.size(), 1u);
    EXPECT_EQ(std::get<core::MemoMetadata>(records[0]).title, changed.title);
    EXPECT_TRUE(std::holds_alternative<std::monostate>(first.ping()));
    EXPECT_TRUE(std::holds_alternative<std::monostate>(second.ping()));
    EXPECT_FALSE(fs::exists(paths.application.state / "index/normal.msgpack"));
  }
  ASSERT_TRUE(until([&] { return all_exited(); }));
  EXPECT_TRUE(fs::exists(paths.application.state / "index/normal.msgpack"));
  EXPECT_FALSE(fs::exists(paths.application.state / "session.marker"));
}

TEST_F(MetadataAccessIntegration,
       MissingWrongTypeAndStaleErrorsLeaveConnectionUsableWithoutDiscovery) {
  auto connection_session = connect();
  folio::test::BlockingFrontend connection(connection_session);
  auto other_session = connect();
  folio::test::BlockingFrontend other(other_session);
  app::RecordQuery invalid;
  invalid.filters.log_date.from = std::chrono::year{2027} / 2 / 30;
  auto rejected = connection.query_records(invalid);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(rejected));
  EXPECT_EQ(std::get<app::ApplicationError>(rejected).category, app::ErrorCategory::InvalidRequest);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.ping()));
  auto wrong = connection.load_todo(memo.id());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(wrong));
  EXPECT_EQ(std::get<app::ApplicationError>(wrong).reason, app::ErrorReason::WrongRecordType);
  auto missing = connection.load_memo(core::Id::generate());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(missing));
  EXPECT_EQ(std::get<app::ApplicationError>(missing).reason, app::ErrorReason::NotFound);
  auto locator = repository.locate_record(core::RecordType::Memo, memo.id());
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  // Malformed external content must not affect the already-cached metadata or a targeted load.
  std::ofstream(paths.normal_root / "memos/unrelated.md") << "malformed external Record";
  EXPECT_TRUE(std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(
      connection.load_memo(memo.id())));
  fs::remove(paths.normal_root / std::get<fs::path>(locator));
  auto stale = connection.load_memo(memo.id());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(stale));
  EXPECT_EQ(std::get<app::ApplicationError>(stale).reason, app::ErrorReason::StaleLocation);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.ping()));
  EXPECT_FALSE(fs::exists(paths.application.state / "index/normal.msgpack"));
  // Request-specific failures must not be broadcast or terminate other sessions.
  auto browsed = other.browse(core::RecordType::Memo);
  ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(browsed));
  EXPECT_EQ(std::get<app::Annotated<app::BrowseResult>>(browsed).value.records.size(), 1u);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(other.ping()));
}
TEST_F(MetadataAccessIntegration, LargeQueryRequestUsesOneMessageAndConnectionRemainsUsable) {
  auto connection_session = connect();
  folio::test::BlockingFrontend connection(connection_session);
  app::RecordQuery query;
  query.type = core::RecordType::Memo;
  query.filters.title_contains = std::string(150000, 'z');
  auto result = connection.query_records(query);
  ASSERT_TRUE(std::holds_alternative<app::Annotated<std::vector<core::RecordMetadata>>>(result));
  EXPECT_TRUE(std::get<app::Annotated<std::vector<core::RecordMetadata>>>(result).value.empty());
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.ping()));
  EXPECT_TRUE(std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(
      connection.load_memo(memo.id())));
  EXPECT_TRUE(
      std::holds_alternative<app::ApplicationError>(connection.load_log(core::Id::generate())));
  EXPECT_TRUE(std::holds_alternative<app::Annotated<std::vector<core::DirectoryMetadata>>>(
      connection.list_directories(core::DirectoryKind::Memo)));
}

TEST_F(MetadataAccessIntegration, PartialRequestWaitsForCompletionWithoutBlockingOtherConnections) {
  auto keeper_session = connect();
  folio::test::BlockingFrontend keeper(keeper_session);
  auto stream = raw_connection();
  const auto request = std::get<std::string>(
      ipc::codec::encode<ipc::OperationRequest>(ipc::LoadMemoRequest{memo.id()}));
  const auto bytes = ipc::encode_message({ipc::MessageKind::Request, ipc::payload_bytes(request)});
  ASSERT_TRUE(send_bytes(stream, std::string_view(bytes).substr(0, bytes.size() - 1)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(keeper.ping()));
  std::array<std::byte, 8> unexpected{};
  auto pending = stream.read(unexpected);
  ASSERT_TRUE(std::holds_alternative<std::size_t>(pending));
  EXPECT_EQ(std::get<std::size_t>(pending), 0u);
  ASSERT_TRUE(send_bytes(stream, std::string_view(bytes).substr(bytes.size() - 1)));
  auto accepted = receive(stream);
  ASSERT_TRUE(accepted);
  EXPECT_EQ(accepted->kind, ipc::MessageKind::Accepted);
  EXPECT_TRUE(accepted->payload.empty());
  auto response = receive(stream);
  ASSERT_TRUE(response);
  EXPECT_EQ(response->kind, ipc::MessageKind::Response);
  auto decoded = ipc::codec::decode<ipc::OperationResponse>(ipc::payload_text(response->payload));
  ASSERT_TRUE(std::holds_alternative<ipc::OperationResponse>(decoded));
  EXPECT_TRUE(std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(
      std::get<ipc::OperationResponse>(decoded)));
}

TEST_F(MetadataAccessIntegration,
       PrematureDisconnectAndInvalidMessagesDoNotAffectOtherConnections) {
  auto keeper_session = connect();
  folio::test::BlockingFrontend keeper(keeper_session);
  {
    auto stream = raw_connection();
    const auto bytes =
        ipc::encode_message({ipc::MessageKind::Request, ipc::payload_bytes("incomplete")});
    ASSERT_TRUE(send_bytes(stream, std::string_view(bytes).substr(0, bytes.size() - 1)));
    // Closing the stream must not dispatch its incomplete request.
  }
  {
    auto stream = raw_connection();
    ASSERT_TRUE(send(stream, {ipc::MessageKind::Response, {}}));
    auto rejected = receive(stream);
    ASSERT_TRUE(rejected);
    EXPECT_EQ(rejected->kind, ipc::MessageKind::Reject);
  }
  EXPECT_TRUE(std::holds_alternative<std::monostate>(keeper.ping()));
  EXPECT_FALSE(fs::exists(paths.application.state / "index/normal.msgpack"));
}

TEST_F(MetadataAccessIntegration, MalformedCompleteRequestsKeepApplicationErrorSemantics) {
  auto keeper_session = connect();
  folio::test::BlockingFrontend keeper(keeper_session);
  for (const auto& payload : {std::string{}, std::string("malformed")}) {
    auto stream = raw_connection();
    ASSERT_TRUE(send(stream, {ipc::MessageKind::Request, ipc::payload_bytes(payload)}));
    auto message = receive(stream);
    ASSERT_TRUE(message);
    ASSERT_EQ(message->kind, ipc::MessageKind::Rejected);
    auto decoded = ipc::codec::decode<app::ApplicationError>(ipc::payload_text(message->payload));
    ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(decoded));
    EXPECT_EQ(std::get<app::ApplicationError>(decoded).reason, app::ErrorReason::InvalidQuery);
    ASSERT_TRUE(send(stream, {ipc::MessageKind::Ping, {}}));
    auto pong = receive(stream);
    ASSERT_TRUE(pong);
    EXPECT_EQ(pong->kind, ipc::MessageKind::Pong);
  }
}
} // namespace

TEST_F(MetadataAccessIntegration,
       MutationOrchestratorAndEditLocksShareExistingConnectionAndBackend) {
  {
    auto first_session = connect();
    folio::test::BlockingFrontend first(first_session);
    auto second_session = connect();
    folio::test::BlockingFrontend second(second_session);
    auto dir_result =
        first.create(app::MutationId::generate(), core::DirectoryKind::Memo, "Projects");
    ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::DirectoryMetadata>>(dir_result));
    auto dir_response = std::get<app::MutationResponse<core::DirectoryMetadata>>(dir_result);
    ASSERT_TRUE(std::holds_alternative<core::DirectoryMetadata>(dir_response.result));
    auto directory = std::get<core::DirectoryMetadata>(dir_response.result);
    auto create_id = app::MutationId::generate();
    auto created = first.create(
        create_id, app::MemoEditableFields{"Created", "original body", {{"tag"}}}, time, time, {});
    ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::MemoMetadata>>(created));
    auto response = std::get<app::MutationResponse<core::MemoMetadata>>(created);
    EXPECT_EQ(response.mutation_id, create_id);
    ASSERT_TRUE(std::holds_alternative<core::MemoMetadata>(response.result));
    const auto record = std::get<core::MemoMetadata>(response.result);
    EXPECT_NE(record.id, memo.id());
    auto editing = first.acquire_edit(record.id);
    ASSERT_TRUE(std::holds_alternative<std::monostate>(editing));
    auto editable = first.load_memo(record.id);
    ASSERT_TRUE(
        std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(editable));
    EXPECT_EQ(std::get<folio::application::Annotated<core::Memo::Snapshot>>(editable).value.content,
              "original body");
    auto denied = second.move(app::MutationId::generate(), record.id, directory.id, time);
    ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::RecordMetadata>>(denied));
    auto rejected = std::get<app::MutationFailure>(
        std::get<app::MutationResponse<core::RecordMetadata>>(denied).result);
    EXPECT_EQ(rejected.error.reason, app::ErrorReason::LockConflict);
    EXPECT_EQ(rejected.status, app::AuthoritativeChangeStatus::NotApplied);
    EXPECT_TRUE(std::holds_alternative<std::monostate>(first.ping()));
    EXPECT_TRUE(std::holds_alternative<std::monostate>(second.ping()));
    const core::TimestampContext changed{time.timestamp + 1h, "Asia/Shanghai", "frontend"};
    auto moved = first.move(app::MutationId::generate(), record.id, directory.id, changed);
#ifdef _WIN32
    EXPECT_EQ(std::get<app::MutationFailure>(
                  std::get<app::MutationResponse<core::RecordMetadata>>(moved).result)
                  .status,
              app::AuthoritativeChangeStatus::Unknown);
#else
    ASSERT_TRUE(std::holds_alternative<core::RecordMetadata>(
        std::get<app::MutationResponse<core::RecordMetadata>>(moved).result));
#endif
    auto updated = first.update(
        app::MutationId::generate(), record.id,
        app::MemoEditableFields{"Edited", std::string(100 * 1024, 'e'), {{"edited"}}}, changed);
    ASSERT_TRUE(std::holds_alternative<core::MemoMetadata>(
        std::get<app::MutationResponse<core::MemoMetadata>>(updated).result));
    auto loaded = second.load_memo(record.id);
    ASSERT_TRUE(
        std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(loaded));
    auto state = std::get<folio::application::Annotated<core::Memo::Snapshot>>(loaded).value;
    EXPECT_EQ(state.directory_id, directory.id);
    EXPECT_EQ(state.content.size(), 100u * 1024u);
    EXPECT_EQ(state.created.timestamp, time.timestamp);
    EXPECT_EQ(state.modified.timezone, changed.timezone);
    EXPECT_TRUE(std::holds_alternative<std::monostate>(first.release_edit(record.id)));
    EXPECT_TRUE(std::holds_alternative<std::monostate>(second.acquire_edit(record.id)));
    // Directory rename uses the same ownership rules, without locking members.
    EXPECT_TRUE(std::holds_alternative<std::monostate>(first.acquire_edit(directory.id)));
    auto blocked = second.rename_directory(app::MutationId::generate(), directory.id, "Denied");
    EXPECT_EQ(std::get<app::MutationFailure>(
                  std::get<app::MutationResponse<core::DirectoryMetadata>>(blocked).result)
                  .error.reason,
              app::ErrorReason::LockConflict);
    auto renamed = first.rename_directory(app::MutationId::generate(), directory.id, "Renamed");
    EXPECT_TRUE(std::holds_alternative<core::DirectoryMetadata>(
        std::get<app::MutationResponse<core::DirectoryMetadata>>(renamed).result));
    auto root = second.browse(directory.id);
    ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(root));
    EXPECT_EQ(std::get<app::Annotated<app::BrowseResult>>(root).value.records.size(), 1u);
  }
  ASSERT_TRUE(until([&] { return all_exited(); }));
  EXPECT_FALSE(fs::exists(paths.application.state / "session.marker"));
  EXPECT_TRUE(fs::exists(paths.application.state / "index/normal.msgpack"));
}

namespace {
TEST_F(MetadataAccessIntegration, CheckAndRefreshUseExistingConnectionAndKeepBrowseCatalogOnly) {
  auto connection_session = connect();
  folio::test::BlockingFrontend connection(connection_session);
  ASSERT_EQ(
      std::get<app::ConsistencyCheckResult>(connection.check_consistency(core::RecordType::Memo)),
      app::ConsistencyCheckResult::NoAnomalyDetected);
  const auto old_path =
      paths.normal_root /
      std::get<fs::path>(repository.locate_record(core::RecordType::Memo, memo.id()));
  fs::rename(old_path, old_path.parent_path() / "renamed.md");
  auto loaded = connection.load_memo(memo.id());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(loaded));
  EXPECT_EQ(std::get<app::ApplicationError>(loaded).reason, app::ErrorReason::StaleLocation);
  auto browse = connection.browse(core::RecordType::Memo);
  ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(browse));
  EXPECT_EQ(std::get<app::Annotated<app::BrowseResult>>(browse).value.records.size(), 1u);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.refresh()));
  EXPECT_TRUE(std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(
      connection.load_memo(memo.id())));
  std::ofstream(paths.normal_root / "memos" / "extra.txt") << "extra";
  EXPECT_EQ(
      std::get<app::ConsistencyCheckResult>(connection.check_consistency(core::RecordType::Memo)),
      app::ConsistencyCheckResult::NoAnomalyDetected);
  // A second Frontend shares the session observation, even after Refresh and
  // external changes. Repeated navigation must not trigger another disk check.
  auto second_session = connect();
  folio::test::BlockingFrontend second(second_session);
  EXPECT_EQ(std::get<app::ConsistencyCheckResult>(second.check_consistency(core::RecordType::Memo)),
            app::ConsistencyCheckResult::NoAnomalyDetected);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.refresh(app::DirectoryScanScope{
      app::DirectoryRef{core::RecordType::Memo}, app::RefreshTraversal::Immediate})));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(connection.ping()));
}
} // namespace

namespace {
TEST_F(MetadataAccessIntegration, PushReportsMetadataContentMembershipRefreshAndLockChanges) {
  auto viewer_session = connect();
  folio::test::BlockingFrontend viewer(viewer_session);
  auto editor_session = connect();
  std::optional<folio::test::BlockingFrontend> editor{std::in_place, editor_session};
  auto await = [&](auto matches) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (folio::test::wait_push_notifications(viewer, deadline)) {
      for (const auto& notification : viewer.connection_session().take())
        if (matches(notification)) return true;
    }
    return false;
  };
  auto lock_event = [&](const app::PushNotification& value) {
    const auto* lock = std::get_if<app::EditLockChangeNotice>(&value);
    return lock && lock->id == memo.id();
  };
  ASSERT_TRUE(std::holds_alternative<std::monostate>(editor->acquire_edit(memo.id())));
  EXPECT_TRUE(await(lock_event));
  auto title_only = editor->update(app::MutationId::generate(), memo.id(),
                                   app::MemoEditableFields{"New title", memo.content(), {}}, time);
  ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::MemoMetadata>>(title_only));
  EXPECT_TRUE(await([&](const app::PushNotification& value) {
    const auto* record = std::get_if<app::RecordChangeNotice>(&value);
    return record && record->id == memo.id() && record->metadata && !record->content;
  }));
  auto body = editor->update(app::MutationId::generate(), memo.id(),
                             app::MemoEditableFields{"New title", "Changed body", {}}, time);
  ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::MemoMetadata>>(body));
  EXPECT_TRUE(await([&](const app::PushNotification& value) {
    const auto* record = std::get_if<app::RecordChangeNotice>(&value);
    return record && record->id == memo.id() && record->metadata && record->content;
  }));
  auto directory = editor->create(app::MutationId::generate(), core::DirectoryKind::Memo, "Folder");
  ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::DirectoryMetadata>>(directory));
  auto metadata = std::get<core::DirectoryMetadata>(
      std::get<app::MutationResponse<core::DirectoryMetadata>>(directory).result);
  EXPECT_TRUE(await([](const app::PushNotification& value) {
    const auto* catalog = std::get_if<app::CatalogChangeNotice>(&value);
    return catalog && !catalog->content;
  }));
  auto moved = editor->move(app::MutationId::generate(), memo.id(), metadata.id, time);
  ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::RecordMetadata>>(moved));
  EXPECT_TRUE(await([&](const app::PushNotification& value) {
    const auto* record = std::get_if<app::RecordChangeNotice>(&value);
    return record && record->id == memo.id() && !record->content;
  }));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(editor->release_edit(memo.id())));
  EXPECT_TRUE(await(lock_event));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(editor->acquire_edit(memo.id())));
  EXPECT_TRUE(await(lock_event));
  editor.reset();
  editor_session.reset();
  EXPECT_TRUE(await(lock_event)); // Prompt cleanup, no unrelated editing request needed.
  EXPECT_TRUE(std::holds_alternative<std::monostate>(viewer.acquire_edit(memo.id())));
  EXPECT_TRUE(await(lock_event)); // Initiator also receives its own invalidation.
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      viewer.refresh(app::DirectoryScanScope{metadata.id, app::RefreshTraversal::Immediate})));
  EXPECT_TRUE(await([&](const app::PushNotification& value) {
    const auto* catalog = std::get_if<app::CatalogChangeNotice>(&value);
    if (!catalog || !catalog->content) return false;
    const auto* scope = std::get_if<app::DirectoryScanScope>(&catalog->scope);
    return scope && std::holds_alternative<core::Id>(scope->directory) &&
           std::get<core::Id>(scope->directory) == metadata.id;
  }));
}
TEST_F(MetadataAccessIntegration, RequestErrorsAreNotBroadcastAndReconnectDoesNotReplayPush) {
  auto viewer_session = connect();
  folio::test::BlockingFrontend viewer(viewer_session);
  {
    auto editor_session = connect();
    folio::test::BlockingFrontend editor(editor_session);
    auto missing = editor.load_memo(core::Id::generate());
    ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(missing));
    EXPECT_FALSE(
        folio::test::wait_push_notifications(viewer, std::chrono::steady_clock::now() + 20ms));
    EXPECT_TRUE(std::holds_alternative<std::monostate>(editor.acquire_edit(memo.id())));
    EXPECT_TRUE(
        folio::test::wait_push_notifications(viewer, std::chrono::steady_clock::now() + 3s));
    viewer.connection_session().take();
  }
  EXPECT_TRUE(folio::test::wait_push_notifications(viewer, std::chrono::steady_clock::now() + 3s));
  viewer.connection_session().take();
  auto reconnected_session = connect();
  folio::test::BlockingFrontend reconnected(reconnected_session);
  EXPECT_FALSE(
      folio::test::wait_push_notifications(reconnected, std::chrono::steady_clock::now() + 20ms));
  EXPECT_TRUE(reconnected.connection_session().take().empty());
  EXPECT_TRUE(std::holds_alternative<folio::application::Annotated<core::Memo::Snapshot>>(
      reconnected.load_memo(memo.id())));
}
} // namespace

TEST_F(MetadataAccessIntegration, HandleKeepsSingleSlotUntilCompletionIsConsumed) {
  std::promise<void> release;
  auto released = release.get_future();
  std::atomic<bool> woke = false;
  bool applied = false;
  app::BackendConnectionHandle runtime(connect(), [&] { woke = true; });
  ASSERT_TRUE(runtime.connection_session().submit([&](app::ConnectionSession&) {
    released.wait();
    return [&] { applied = true; };
  }));
  EXPECT_FALSE(runtime.connection_session().submit([](auto&) { return [] {}; }));
  EXPECT_FALSE(applied);
  release.set_value();
  ASSERT_TRUE(until([&] { return woke.load(); }));
  EXPECT_FALSE(applied);
  EXPECT_FALSE(runtime.connection_session().submit([](auto&) { return [] {}; }));
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  const auto consumed = runtime.take_pending_work();
  EXPECT_FALSE(consumed.completion);
  runtime.process_completion();
  EXPECT_TRUE(applied);
  EXPECT_TRUE(runtime.connection_session().submit([](auto&) { return [] {}; }));
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, HandleTakesExclusiveSessionOwnership) {
  auto session = connect();
  auto* transport = session.get();
  app::BackendConnectionHandle handle(std::move(session), [] {});
  EXPECT_FALSE(session);
  EXPECT_EQ(&handle.connection_session(), transport);
  bool applied = false;
  ASSERT_TRUE(handle.ping([&](auto result) {
    EXPECT_TRUE(std::holds_alternative<std::monostate>(result));
    applied = true;
  }));
  ASSERT_TRUE(until([&] { return handle.take_pending_work().completion; }));
  handle.process_completion();
  EXPECT_TRUE(applied);
  handle.finish_requests();
}

TEST_F(MetadataAccessIntegration, QueryCompletionDoesNotRetainDestroyedController) {
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto queries = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  std::weak_ptr<folio::tui::BrowserQueryController> lifetime = queries;
  queries->select(core::RecordType::Log);
  // Destroy the target before consuming completion, even if IPC is still running.
  queries.reset();
  EXPECT_TRUE(lifetime.expired());
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  EXPECT_NO_THROW(runtime.process_completion());
  bool delivered = false;
  ASSERT_TRUE(runtime.query_records({}, [&](auto) { delivered = true; }));
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  EXPECT_TRUE(delivered); // Abandoned delivery still releases the single request slot.
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, RetainedBrowserChildrenLoseParentContextSafely) {
  using namespace folio::tui;
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto queries = std::make_shared<BrowserQueryController>(runtime);
  std::shared_ptr<TopBar> top;
  ftxui::Component entries;
  std::weak_ptr<BrowserPage> lifetime;
  {
    TuiShell shell(
        {}, [] { return ftxui::text(""); }, [] {}, default_color_scheme(),
        std::make_shared<UiServices>(*queries, [] {}), BrowserPage::initial_location());
    auto page = std::dynamic_pointer_cast<BrowserPage>(shell.page());
    lifetime = page;
    auto location = shell.navigation_manager()->current_location();
    top = std::dynamic_pointer_cast<TopBar>(page->resolve_child(location.back(), {location, 1}));
    ASSERT_TRUE(top);
    entries = page->ChildAt(0)->ChildAt(1);
  }
  EXPECT_TRUE(lifetime.expired());
  ASSERT_TRUE(entries);
  EXPECT_FALSE(entries->Focusable());
  EXPECT_FALSE(entries->OnEvent(ftxui::Event::ArrowDown));
  EXPECT_NO_THROW(entries->Render());
  EXPECT_NO_THROW(top->Render());
  EXPECT_NO_THROW(top->OnEvent(ftxui::Event::Return));
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, HandleQueryNavigationDiscardsObsoleteCompletion) {
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  // Keep the slot busy so multiple navigation changes collapse to the latest intent.
  std::promise<void> release;
  auto released = release.get_future();
  ASSERT_TRUE(runtime.connection_session().submit([&](app::ConnectionSession&) {
    released.wait();
    return [] {};
  }));
  queries.select(core::RecordType::Log);
  queries.select(core::RecordType::Memo);
  release.set_value();
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  queries.resume_pending(); // Submit Memo, then navigate before applying its result.
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  queries.select(core::RecordType::Todo);
  runtime.process_completion();
  EXPECT_FALSE(queries.result());
  EXPECT_TRUE(queries.loading());
  queries.resume_pending();
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  ASSERT_TRUE(queries.result());
  EXPECT_FALSE(queries.loading());
  EXPECT_EQ(queries.query_type(), core::RecordType::Todo);
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, HandleRetainsPushUntilQueryCompletionThenReloads) {
  auto session = connect();
  auto* transport = session.get();
  app::BackendConnectionHandle runtime(std::move(session), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  queries.select(core::RecordType::Memo);
  // Do not consume completion yet. A separate session changes the Catalog.
  auto writer_session = connect();
  folio::test::BlockingFrontend writer(writer_session);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(writer.acquire_edit(memo.id())));
  auto changed = writer.update(app::MutationId::generate(), memo.id(),
                               app::MemoEditableFields{"new title", "body", {}}, time);
  ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::MemoMetadata>>(changed));
  ASSERT_TRUE(transport->wait());
  auto work = runtime.take_pending_work();
  ASSERT_TRUE(work.completion);
  runtime.process_completion();
  EXPECT_TRUE(queries.result());
  ASSERT_TRUE(work.push_notifications);
  auto notices = runtime.take_push_notifications();
  ASSERT_FALSE(notices.empty());
  queries.invalidate();
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  const auto& records =
      std::get<app::Annotated<std::vector<core::RecordMetadata>>>(*queries.result()).value;
  ASSERT_EQ(records.size(), 1u);
  EXPECT_EQ(std::get<core::MemoMetadata>(records.front()).title, "new title");
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, HandleRequestExceptionClosesSessionAndReachesMainThread) {
  app::BackendConnectionHandle runtime(connect(), [] {});
  ASSERT_TRUE(runtime.connection_session().submit(
      [](app::ConnectionSession&) -> app::ConnectionSession::Completion {
        throw std::runtime_error("synthetic request failure");
      }));
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  EXPECT_THROW(runtime.process_completion(), std::runtime_error);
  EXPECT_FALSE(runtime.connected());
  EXPECT_FALSE(runtime.connection_session().submit([](auto&) { return [] {}; }));
  EXPECT_NO_THROW(runtime.finish_requests());
}

TEST_F(MetadataAccessIntegration, TypedHandleCallsDeliverResultsOnlyOnMainThread) {
  app::BackendConnectionHandle runtime(connect(), [] {});
  const auto main_thread = std::this_thread::get_id();
  bool applied = false;
  app::RecordQuery query;
  query.type = core::RecordType::Memo;
  ASSERT_TRUE(runtime.query_records(query, [&](auto result) {
    EXPECT_EQ(std::this_thread::get_id(), main_thread);
    const auto* records = std::get_if<app::Annotated<std::vector<core::RecordMetadata>>>(&result);
    ASSERT_NE(records, nullptr);
    ASSERT_EQ(records->value.size(), 1u);
    EXPECT_EQ(std::get<core::MemoMetadata>(records->value.front()).id, memo.id());
    applied = true;
  }));
  EXPECT_FALSE(runtime.ping([](auto) { FAIL() << "Rejected request callback ran"; }));
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  EXPECT_FALSE(applied);
  runtime.process_completion();
  EXPECT_TRUE(applied);
  bool acquired = false;
  ASSERT_TRUE(runtime.acquire_edit(memo.id(), [&](auto result) {
    EXPECT_EQ(std::this_thread::get_id(), main_thread);
    acquired = std::holds_alternative<std::monostate>(result);
  }));
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  EXPECT_TRUE(acquired);
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, BrowserCursorMovesBetweenRegionsWithoutActivatingTabs) {
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  queries.select(core::RecordType::Memo);
  folio::tui::UiServices services(queries, [] {});
  auto entries = std::dynamic_pointer_cast<folio::tui::MemosExplorer>(
      folio::tui::Explorer::browser_anchor(folio::tui::BrowserKind::Memos).construct(&services));
  auto tabs = std::make_shared<folio::tui::TopBar>(
      [](auto) { ADD_FAILURE() << "Cursor movement must not activate a module"; },
      [] { return folio::tui::BrowserKind::Memos; });
  auto page = ftxui::Container::Vertical({tabs, entries});
  EXPECT_FALSE(entries->Focusable());
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  ASSERT_TRUE(entries->Focusable());
  // Rendering reconciles ListView's item count with the completed query.
  ftxui::Screen screen(100, 24);
  ftxui::Render(screen, page->Render());
  EXPECT_TRUE(tabs->Focused());
  EXPECT_TRUE(page->OnEvent(ftxui::Event::Tab));
  EXPECT_TRUE(entries->Focused());
  EXPECT_TRUE(entries->ChildAt(0)->Focused());
  // Down at the last row stays put; Up at the first row returns to the Top Bar.
  EXPECT_TRUE(page->OnEvent(ftxui::Event::ArrowDown));
  EXPECT_TRUE(entries->Focused());
  EXPECT_TRUE(page->OnEvent(ftxui::Event::ArrowUp));
  EXPECT_TRUE(tabs->Focused());
  EXPECT_TRUE(page->OnEvent(ftxui::Event::ArrowDown));
  EXPECT_TRUE(entries->Focused());
  EXPECT_FALSE(page->OnEvent(ftxui::Event::Return));
  EXPECT_TRUE(page->OnEvent(ftxui::Event::TabReverse));
  EXPECT_TRUE(tabs->Focused());
  queries.invalidate();
  EXPECT_FALSE(entries->Focusable());
  EXPECT_FALSE(page->OnEvent(ftxui::Event::Tab));
  EXPECT_TRUE(tabs->Focused());
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, BrowserRendersAndHandlesNavigationWhileRequestIsBlocked) {
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  queries.select(core::RecordType::Memo);
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  folio::tui::UiServices services(queries, [] {});
  int displayed = 1;
  ftxui::Components explorers;
  for (auto kind : {folio::tui::BrowserKind::Logs, folio::tui::BrowserKind::Memos,
                    folio::tui::BrowserKind::Todos})
    explorers.push_back(std::dynamic_pointer_cast<folio::tui::Explorer>(
        folio::tui::Explorer::browser_anchor(kind).construct(&services)));
  auto entries = ftxui::Container::Tab(std::move(explorers), &displayed);
  folio::tui::BrowserKind active = folio::tui::BrowserKind::Memos;
  auto tabs = std::make_shared<folio::tui::TopBar>(
      [&](auto section) {
        active = section;
        displayed = static_cast<int>(section);
        queries.select(section == folio::tui::BrowserKind::Logs    ? core::RecordType::Log
                       : section == folio::tui::BrowserKind::Memos ? core::RecordType::Memo
                                                                   : core::RecordType::Todo);
      },
      [&] { return active; });
  auto page = ftxui::Container::Vertical({tabs, entries});
  ftxui::Screen initial(100, 24);
  ftxui::Render(initial, page->Render());
  EXPECT_NE(initial.ToString().find("Long memo"), std::string::npos);

  std::promise<void> release;
  auto released = release.get_future();
  const bool submitted = runtime.connection_session().submit([&](app::ConnectionSession&) {
    released.wait();
    return [] {};
  });
  ASSERT_TRUE(submitted);
  // Release even if an assertion fails, so teardown never waits on this test gate.
  struct ReleaseGate {
    std::promise<void>& promise;
    app::BackendConnectionHandle& runtime;
    ~ReleaseGate() {
      promise.set_value();
      runtime.finish_requests();
    }
  } gate{release, runtime};
  queries.select(core::RecordType::Memo);
  EXPECT_TRUE(queries.loading());
  ftxui::Screen pending(100, 24);
  ftxui::Render(pending, page->Render());
  EXPECT_EQ(pending.ToString().find("Long memo"), std::string::npos);
  EXPECT_NE(pending.ToString().find("NAME / TITLE"), std::string::npos);
  EXPECT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
  EXPECT_TRUE(page->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(queries.query_type(), core::RecordType::Memo);
  EXPECT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
  EXPECT_TRUE(page->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(queries.query_type(), core::RecordType::Todo);
  ftxui::Screen todos(100, 24);
  ftxui::Render(todos, page->Render());
  EXPECT_NE(todos.ToString().find("PRIORITY"), std::string::npos);
  EXPECT_TRUE(queries.loading());
}

TEST_F(MetadataAccessIntegration, NavigationControlsActualBrowserAndRejectsStaleQueries) {
  using namespace folio::tui;
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  std::shared_ptr<BrowserPage> browser;
  TuiShell shell(
      ftxui::Component{}, [&] { return browser->feedback(); }, [] {}, default_color_scheme(),
      std::make_shared<UiServices>(queries, [] {}), BrowserPage::initial_location());
  browser = std::dynamic_pointer_cast<BrowserPage>(shell.page());
  ASSERT_NE(browser, nullptr);
  auto* navigation = shell.navigation_manager();
  ASSERT_NE(navigation, nullptr);
  const auto anchor = navigation->history_start();
  ASSERT_EQ(anchor.size(), 3u);
  EXPECT_TRUE(anchor.front().is<BrowserPage>());
  EXPECT_TRUE(anchor[1].is<TopBar>());
  EXPECT_EQ(Explorer::browser_kind(anchor.back()), BrowserKind::Logs);
  EXPECT_EQ(navigation->current_location().size(), 2u); // Initial Top Bar focus.
  EXPECT_EQ(queries.query_type(), core::RecordType::Log);
  const auto children = browser->children({anchor, 1});
  ASSERT_EQ(children.size(), 1u);
  auto top_bar = browser->resolve_child(children.front().destination().back(), {anchor, 1});
  ASSERT_NE(top_bar, nullptr);
  auto top = top_bar;
  const auto browsers = top->children({anchor, 2});
  ASSERT_EQ(browsers.size(), 3u);
  EXPECT_EQ(Explorer::browser_kind(browsers[1].destination().back()), BrowserKind::Memos);
  // Lookup must not construct or select a lazy browser.
  EXPECT_EQ(top->resolve_child(browsers[1].destination().back(), {anchor, 2}), nullptr);
  EXPECT_EQ(top->resolve_child(browsers[1].destination().back(), {anchor, 2}), nullptr);
  EXPECT_EQ(browser->active_browser(), BrowserKind::Logs);
  EXPECT_EQ(queries.query_type(), core::RecordType::Log);

  EXPECT_TRUE(top->cross_targets({anchor, 2}).empty());
  auto memos_location = browsers[1].destination();
  EXPECT_THROW(navigation->cross(browsers[1]), std::logic_error);
  EXPECT_EQ(navigation->current_location().size(), 2u);
  EXPECT_EQ(top->resolve_child(navigation::Anchor{core::RecordType::Memo}, {anchor, 2}), nullptr);
  EXPECT_EQ(navigation->up(), navigation::Result::Unchanged); // Browser Page is not visitable.

  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowRight));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Logs);
  EXPECT_EQ(navigation->history().size(), 1u);
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Memos);
  EXPECT_EQ(navigation->current_location(), memos_location); // Structural Down.
  EXPECT_EQ(queries.query_type(), core::RecordType::Memo);
  EXPECT_EQ(navigation->history_back(), navigation::Result::Unchanged);
  EXPECT_EQ(navigation->history_start(), anchor);
  EXPECT_EQ(navigation->history().front(), navigation->current_location());
  // Initial Logs request may complete after switching. It must never populate Memos.
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  EXPECT_FALSE(queries.result());
  EXPECT_TRUE(queries.loading());
  queries.resume_pending();
  ASSERT_TRUE(until([&] { return runtime.take_pending_work().completion; }));
  runtime.process_completion();
  ftxui::Screen memos(100, 24);
  ftxui::Render(memos, browser->Render());
  EXPECT_NE(memos.ToString().find("NAME / TITLE"), std::string::npos);
  EXPECT_NE(memos.ToString().find("Long memo"), std::string::npos);
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowDown));
  ASSERT_EQ(navigation->current_location().size(), 4u);
  EXPECT_EQ(navigation->current_location().back().get_if<BrowsePosition>()->id, memo.id());
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape)); // Entry -> Root remains Exact.
  EXPECT_EQ(navigation->current_location().size(), 3u);
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  EXPECT_EQ(navigation->current_location().size(), 2u);
  EXPECT_EQ(browser->active_browser(), BrowserKind::Memos);
  EXPECT_FALSE(queries.loading()); // Up is presentation navigation, not another Query.
  const auto top_bar_location = navigation->current_location();
  const auto top_bar_history = navigation->history();
  const auto top_bar_history_cursor = navigation->history_cursor();
  for (int repeat = 0; repeat < 2; ++repeat) {
    EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
    EXPECT_EQ(navigation->current_location(), top_bar_location);
    EXPECT_EQ(navigation->history(), top_bar_history);
    EXPECT_EQ(navigation->history_cursor(), top_bar_history_cursor);
    EXPECT_EQ(browser->active_browser(), BrowserKind::Memos);
  }
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowDown));
  EXPECT_EQ(navigation->current_location().size(), 4u);
  EXPECT_FALSE(queries.loading());
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  // Escape returned structurally Up to Top Bar; Right now targets Todos.
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowRight));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Todos);
  EXPECT_EQ(queries.query_type(), core::RecordType::Todo);
  ftxui::Screen todos(100, 24);
  ftxui::Render(todos, browser->Render());
  EXPECT_NE(todos.ToString().find("PRIORITY"), std::string::npos);
  EXPECT_EQ(navigation->history().size(), 1u);
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, DenseExplorerListsKeepTopBarSeparatorAndColumnHeadersVisible) {
  using namespace folio::tui;
  for (int i = 0; i < 50; ++i) {
    core::Log log{"Sample Log " + std::to_string(i),
                  "",
                  time,
                  {std::chrono::year{2026} / 11 / 23, "UTC", {}},
                  core::Privacy::Normal};
    core::Memo memo{"Sample Memo " + std::to_string(i), "", time};
    core::Todo todo{"Sample Todo " + std::to_string(i), "", time};
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_log(log.snapshot())));
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_memo(memo.snapshot())));
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_todo(todo.snapshot())));
  }
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto queries = std::make_shared<BrowserQueryController>(runtime);
  TuiShell shell(*queries, [] {}, [] { return ftxui::text(""); }, [] {});
  auto page = std::dynamic_pointer_cast<BrowserPage>(shell.page());
  auto complete = [&] {
    return until([&] {
      if (runtime.take_pending_work().completion) runtime.process_completion();
      queries->resume_pending();
      if (!queries->loading()) page->reconcile_navigation();
      return !queries->loading();
    });
  };
  ASSERT_TRUE(complete());
  for (auto kind : {BrowserKind::Logs, BrowserKind::Memos, BrowserKind::Todos}) {
    SCOPED_TRACE(static_cast<int>(kind));
    if (kind != BrowserKind::Logs) {
      ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
      ASSERT_TRUE(page->OnEvent(ftxui::Event::Return));
      ASSERT_TRUE(complete());
    }
    for (int width : {80, 100}) {
      SCOPED_TRACE(width);
      ftxui::Screen screen(width, 24);
      ftxui::Render(screen, page->Render());
      EXPECT_EQ(screen.PixelAt(0, 1).character, "▔");
      EXPECT_EQ(screen.PixelAt(width - 1, 1).character, "▔");
      EXPECT_NE(screen.ToString().find("TITLE"), std::string::npos);
      if (kind == BrowserKind::Todos)
        for (auto label : {"PRIORITY", "DUE DATE", "SUBTASKS"})
          EXPECT_NE(screen.ToString().find(label), std::string::npos);
    }
  }
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, NavigationRestoresEntryCursorAndMousePreservesTabCursor) {
  using namespace folio::tui;
  core::Memo second{"Second memo", "body", time};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_memo(second.snapshot())));
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  auto services = std::make_shared<UiServices>(queries, [] {});
  auto browser = BrowserPage::create(*services);
  TuiShell shell(
      browser, [browser] { return browser->feedback(); }, [] {}, default_color_scheme(), services);
  auto complete = [&] {
    if (!until([&] { return runtime.take_pending_work().completion; })) return false;
    runtime.process_completion();
    queries.resume_pending();
    return true;
  };
  ASSERT_TRUE(complete());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowRight));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  ASSERT_TRUE(complete());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Tab));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowDown));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowDown));
  auto* manager = shell.navigation_manager();
  const auto* position = manager->current_location().back().get_if<BrowsePosition>();
  ASSERT_NE(position, nullptr);
  EXPECT_EQ(position->kind, BrowsePosition::Kind::RecordEntry);
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowRight));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  ASSERT_TRUE(complete());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowLeft));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  ASSERT_TRUE(complete());
  ftxui::Screen screen(100, 24);
  ftxui::Render(screen, browser->Render());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Tab));
  // Restored second entry: one Up stays in the list; the next Up reaches Top Bar.
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowUp));
  EXPECT_FALSE(browser->OnEvent(ftxui::Event::ArrowRight));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowUp));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowRight));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Memos);
  // Top Bar cursor now targets Todos. Mouse activates Logs without moving it.
  ftxui::Screen before_mouse(100, 24);
  ftxui::Render(before_mouse, browser->Render());
  ftxui::Mouse click;
  click.button = ftxui::Mouse::Left;
  click.motion = ftxui::Mouse::Pressed;
  click.x = 5;
  click.y = 0;
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Mouse("", click)));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Logs);
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Todos);
  ASSERT_TRUE(complete());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowLeft));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  ASSERT_TRUE(complete());
  // Leave the Top Bar cursor on Logs while Memos remains active.
  if (queries.loading()) ASSERT_TRUE(complete());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowLeft));
  ftxui::Render(screen, browser->Render());
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Tab));
  ASSERT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  ASSERT_TRUE(shell.OnEvent(ftxui::Event::Escape)); // Record -> Root -> TopBar.
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Memos);
  // Tab returning from content follows the same rule as Escape.
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::ArrowLeft));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Tab));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Tab));
  ASSERT_TRUE(browser->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(browser->active_browser(), BrowserKind::Memos);
  runtime.finish_requests();
}
TEST_F(MetadataAccessIntegration, RegisteredBrowserFactoryNeedsNoAncestorInstances) {
  using namespace folio::tui;
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  UiServices services(queries, [] {});
  std::weak_ptr<BrowserPage> declaring_page;
  const auto declared = [&] {
    auto owner = BrowserPage::create(services);
    declaring_page = owner;
    const navigation::Location prefix{navigation::Anchor::of<BrowserPage>(),
                                      navigation::Anchor::of<TopBar>()};
    auto top = owner->resolve_child(prefix.back(), {prefix, 1});
    return top->children({prefix, 2})[1];
  }();
  ASSERT_TRUE(declaring_page.expired());
  const auto destination = declared.destination().back();
  auto prepared = destination.construct(&services);
  ASSERT_NE(prepared, nullptr);
  EXPECT_EQ(prepared->static_description()->anchor, destination);
  std::weak_ptr<navigation::INavigable> lifetime = prepared;

  // Only now construct the visible composition, adopting the existing target.
  auto page = BrowserPage::create(services, prepared);
  const navigation::Location location{navigation::Anchor::of<BrowserPage>(),
                                      navigation::Anchor::of<TopBar>(), destination};
  auto top_result = page->resolve_child(location[1], {location, 1});
  ASSERT_NE(top_result, nullptr);
  auto mounted_top = top_result;
  auto mounted = mounted_top->resolve_child(destination, {location, 2});
  ASSERT_NE(mounted, nullptr);
  EXPECT_EQ(mounted, prepared);
  EXPECT_FALSE(queries.loading()); // Construction itself submits no request.
  prepared.reset();
  EXPECT_FALSE(lifetime.expired()); // Page/TopBar retains ownership.
  page.reset();
  EXPECT_FALSE(lifetime.expired()); // Resolution itself retains the destination.
  mounted.reset();
  mounted_top.reset();
  top_result.reset();
  EXPECT_TRUE(lifetime.expired());
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, HistoryFactoryPrecedesHostingAndFailurePreservesLocation) {
  using namespace folio::tui;
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(runtime);
  auto& queries = *query_owner;
  struct Services : UiServices {
    using UiServices::UiServices;
    std::vector<std::string> events;
    bool fail = false, throw_factory = false;
    std::weak_ptr<navigation::INavigable> created;
  } services(queries, [] {});
  auto& events = services.events;
  auto& fail = services.fail;
  auto& throw_factory = services.throw_factory;
  auto& created = services.created;
  static const navigation::UnitDeclaration logs{[](const navigation::ConstructionContext& context)
                                                    -> std::shared_ptr<navigation::INavigable> {
    auto& services = dynamic_cast<Services&>(*context.services);
    services.events.push_back("destination");
    if (services.throw_factory) throw std::runtime_error("Factory failure");
    auto result = services.fail
                      ? std::shared_ptr<navigation::INavigable>{}
                      : Explorer::browser_anchor(BrowserKind::Logs).unit()->create(context);
    services.created = result;
    return result;
  }};
  const navigation::Location anchor{navigation::Anchor::of<BrowserPage>(),
                                    navigation::Anchor::of<TopBar>(),
                                    Explorer::browser_anchor(BrowserKind::Logs).with_unit(logs)};
  auto memos = anchor;
  memos.back() = Explorer::browser_anchor(BrowserKind::Memos);

  // Logic-only host double; destinations and their composition are real UI classes.
  class Host final : public navigation::INavigable {
  public:
    const navigation::Location& destination;
    std::vector<std::string>& events;
    std::shared_ptr<BrowserPage> page;
    UiServices& services;
    bool fail_host = false;
    Host(const navigation::Location& destination, std::vector<std::string>& events,
         UiServices& services)
        : destination(destination), events(events), services(services) {}
    std::vector<navigation::Target> children(const navigation::Context& context) const override {
      return {target(navigation::description<BrowserPage>().anchor, context)};
    }
    std::vector<navigation::Target>
    cross_targets(const navigation::Context& context) const override {
      return {target(destination, navigation::CrossMode::Push, context)};
    }
    navigation::Location initial(const navigation::Location& location,
                                 const navigation::UnitDeclaration& unit) const {
      return target(location.back(), unit, {location, location.size() - 1}).destination();
    }
    std::shared_ptr<navigation::INavigable>
    resolve_child(const navigation::Anchor& anchor, const navigation::Context&) const override {
      if (!anchor.is<BrowserPage>()) return {};
      return page;
    }
    void host(const std::shared_ptr<navigation::INavigable>& prepared,
              const navigation::Context&) override {
      if (page) throw std::logic_error("Page already hosted");
      if (fail_host) throw std::runtime_error("Host failure");
      events.push_back("host");
      page = BrowserPage::create(services, prepared);
      if (!page) throw std::logic_error("Empty page");
    }
  } host(memos, events, services);
  navigation::Manager manager(host, host.initial(anchor, logs), {}, &services);
  EXPECT_EQ(events, (std::vector<std::string>{"destination", "host"}));
  ASSERT_EQ(manager.cross(host.cross_targets({manager.current_location(), 0}).front()),
            navigation::Result::Changed);
  std::weak_ptr<BrowserPage> old_page = host.page;
  host.page.reset();
  ASSERT_TRUE(old_page.expired());
  events.clear();
  fail = true;
  EXPECT_THROW(manager.history_back(), std::logic_error);
  EXPECT_EQ(manager.current_location(), memos);
  EXPECT_EQ(manager.history_cursor(), 1u);
  EXPECT_EQ(host.page, nullptr);
  EXPECT_EQ(events, (std::vector<std::string>{"destination"}));
  fail = false;
  host.fail_host = true;
  events.clear();
  EXPECT_THROW(manager.history_back(), std::runtime_error);
  EXPECT_EQ(manager.current_location(), memos);
  EXPECT_EQ(manager.history_cursor(), 1u);
  EXPECT_EQ(host.page, nullptr);
  EXPECT_TRUE(created.expired()); // A rejected destination has no retained owner.
  EXPECT_EQ(events, (std::vector<std::string>{"destination"}));
  host.fail_host = false;
  throw_factory = true;
  EXPECT_THROW(manager.history_back(), std::runtime_error);
  EXPECT_EQ(manager.current_location(), memos);
  EXPECT_EQ(manager.history_cursor(), 1u);
  EXPECT_EQ(host.page, nullptr);
  throw_factory = false;
  events.clear();
  ASSERT_EQ(manager.history_back(), navigation::Result::Changed);
  EXPECT_EQ(manager.current_location(), anchor);
  EXPECT_EQ(events, (std::vector<std::string>{"destination", "host"}));
  ASSERT_EQ(manager.history_forward(), navigation::Result::Changed);
  EXPECT_EQ(manager.current_location(), memos);
  const auto before = events.size();
  ASSERT_EQ(manager.up(), navigation::Result::Changed);
  auto top_instance = host.page->resolve_child(memos[1], {memos, 1});
  const auto declared = top_instance->children({manager.current_location(), 2});
  ASSERT_EQ(manager.down(declared[1]), navigation::Result::Changed);
  EXPECT_EQ(events.size(), before); // Reuse the hosted child, not its factory.
  EXPECT_FALSE(queries.loading());
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, ExplorerHighlightsDirectoryBeforeOpeningAndUpSelectsItAgain) {
  using namespace folio::tui;
  core::Directory directory{core::DirectoryKind::Memo, "Research"};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(directory.kind(), directory.snapshot())));
  core::Memo member{"Inside Research", "body", time};
  member.set_directory_id(directory.id(), time);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_memo(member.snapshot())));
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto queries = std::make_shared<BrowserQueryController>(runtime);
  TuiShell shell(*queries, [] {}, [] { return ftxui::text(""); }, [] {});
  auto page = std::dynamic_pointer_cast<BrowserPage>(shell.page());
  auto complete = [&] {
    return until([&] {
      if (runtime.take_pending_work().completion) runtime.process_completion();
      queries->resume_pending();
      if (!queries->loading()) page->reconcile_navigation();
      return !queries->loading();
    });
  };
  ASSERT_TRUE(complete());
  ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
  ASSERT_TRUE(page->OnEvent(ftxui::Event::Return));
  ASSERT_TRUE(complete());
  ASSERT_EQ(queries->directories().size(), 1u);
  const auto root = shell.navigation_manager()->current_location();
  auto top = page->resolve_child(root[1], {root, 1});
  auto explorer = top->resolve_child(root[2], {root, 2});
  ASSERT_TRUE(explorer);
  EXPECT_EQ(explorer->children({root, root.size()}).size(), 2u);
  ASSERT_TRUE(page->OnEvent(ftxui::Event::Tab));
  auto* manager = shell.navigation_manager();
  const auto highlighted = manager->current_location();
  const auto* entry = highlighted.back().get_if<BrowsePosition>();
  ASSERT_NE(entry, nullptr);
  EXPECT_EQ(entry->kind, BrowsePosition::Kind::DirectoryEntry);
  EXPECT_EQ(entry->id, directory.id());
  ftxui::Screen selected(100, 24);
  ftxui::Render(selected, page->Render());
  bool row_highlighted = false;
  for (int y = 2; y < selected.dimy(); ++y)
    for (int x = 0; x < selected.dimx(); ++x)
      row_highlighted |=
          selected.PixelAt(x, y).background_color == default_color_scheme().primary_container();
  EXPECT_TRUE(row_highlighted); // Focus entry selects and highlights without a cursor key.
  EXPECT_FALSE(queries->directory());
  EXPECT_FALSE(queries->loading()); // Highlighting did not requery or open it.
  ASSERT_TRUE(page->OnEvent(ftxui::Event::Return));
  EXPECT_EQ(manager->current_location().size(), highlighted.size() + 1);
  EXPECT_EQ(queries->directory(), directory.id());
  ASSERT_TRUE(complete());
  EXPECT_TRUE(queries->directories().empty());
  auto result = std::get<app::Annotated<app::RecordMetadataList>>(*queries->result());
  ASSERT_EQ(result.value.size(), 1u);
  EXPECT_EQ(std::get<core::MemoMetadata>(result.value.front()).id, member.id());
  EXPECT_TRUE(shell.OnEvent(ftxui::Event::Escape));
  EXPECT_EQ(manager->current_location(), highlighted);
  EXPECT_FALSE(queries->directory());
  ASSERT_TRUE(complete());
  EXPECT_EQ(manager->history().size(), 1u);
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, ExplorerSlotRestoresAfterDestructionWithoutRetainingTheSession) {
  using namespace folio::tui;
  core::Memo second{"Second", "body", time};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_memo(second.snapshot())));
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto queries = std::make_shared<BrowserQueryController>(runtime);
  auto state = std::make_shared<StatePreservation>();
  std::weak_ptr<StatePreservation> lifetime = state;
  navigation::Location semantic;
  {
    auto services =
        std::make_shared<UiServices>(*queries, [] {}, default_color_scheme(), state, 100ms, 1s);
    auto initial = BrowserPage::initial_location();
    auto complete = [&] {
      return until([&] {
        if (runtime.take_pending_work().completion) runtime.process_completion();
        queries->resume_pending();
        return !queries->loading();
      });
    };
    {
      TuiShell shell(
          {}, [] { return ftxui::text(""); }, [] {}, default_color_scheme(), services, initial);
      auto page = std::dynamic_pointer_cast<BrowserPage>(shell.page());
      ASSERT_TRUE(complete());
      ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
      ASSERT_TRUE(page->OnEvent(ftxui::Event::Return));
      ASSERT_TRUE(complete());
      ASSERT_TRUE(page->OnEvent(ftxui::Event::Tab));
      ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowDown));
      ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowDown));
      for (const auto& anchor : shell.navigation_manager()->current_location())
        semantic.push_back(anchor.identity());
      EXPECT_TRUE(state->empty<ExplorerState>(Explorer::browser_anchor(BrowserKind::Memos)
                                                  .unit())); // Live owner, not a synchronized copy.
    }
    EXPECT_FALSE(state->empty<ExplorerState>(Explorer::browser_anchor(BrowserKind::Memos).unit()));
    EXPECT_FALSE(state->empty<TopBarState>(&navigation::description<TopBar>().unit));
    {
      auto reconstructed = BrowserPage::create(*services);
      auto entry = navigation::Location{navigation::Anchor::of<BrowserPage>()};
      auto resumed = reconstructed->resume({entry, 1});
      ASSERT_TRUE(resumed);
      EXPECT_EQ(resumed->back(), Explorer::browser_anchor(BrowserKind::Memos));
      EXPECT_NE(dynamic_cast<IStatePreservable*>(reconstructed.get()), nullptr);
    }
    {
      TuiShell shell(
          {}, [] { return ftxui::text(""); }, [] {}, default_color_scheme(), services, initial);
      auto page = std::dynamic_pointer_cast<BrowserPage>(shell.page());
      ASSERT_TRUE(complete());
      ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
      ASSERT_TRUE(page->OnEvent(ftxui::Event::Return));
      EXPECT_EQ(shell.navigation_manager()->current_location(), semantic);
      auto* manager = shell.navigation_manager();
      auto page_entry = navigation::Location{manager->current_location().front()};
      auto resumed = page->resume({page_entry, 1});
      ASSERT_TRUE(resumed);
      ASSERT_EQ(resumed->size(), 3u);
      EXPECT_EQ((*resumed)[2], Explorer::browser_anchor(BrowserKind::Memos));
      EXPECT_EQ(&shell.state_preservation(), state.get());
      EXPECT_TRUE(state->empty<ExplorerState>(
          Explorer::browser_anchor(BrowserKind::Memos).unit())); // Reconstruction consumed it.
      ASSERT_TRUE(complete());
      EXPECT_EQ(shell.navigation_manager()->current_location(), semantic);
    }
  }
  state.reset();
  EXPECT_TRUE(lifetime.expired()); // Preserved paths contain no factory capture cycles.
  runtime.finish_requests();
}

TEST_F(MetadataAccessIntegration, MissingRememberedDestinationsFallBackWithinTheirExplorer) {
  using namespace folio::tui;
  app::BackendConnectionHandle runtime(connect(), [] {});
  auto queries = std::make_shared<BrowserQueryController>(runtime);
  for (const bool missing_directory : {false, true}) {
    auto state = std::make_shared<StatePreservation>();
    ExplorerState remembered;
    remembered.last = {navigation::Anchor::of<BrowserPage>(), navigation::Anchor::of<TopBar>(),
                       Explorer::browser_anchor(BrowserKind::Memos).identity()};
    const auto missing = core::Id::generate();
    remembered.last.push_back(
        navigation::Anchor{BrowsePosition{BrowserKind::Memos,
                                          missing_directory ? BrowsePosition::Kind::DirectoryEntry
                                                            : BrowsePosition::Kind::RecordEntry,
                                          missing}});
    if (missing_directory)
      remembered.last.push_back(navigation::Anchor{
          BrowsePosition{BrowserKind::Memos, BrowsePosition::Kind::Directory, missing}});
    for (std::size_t i = 3; i < remembered.last.size(); ++i)
      remembered.last[i] =
          remembered.last[i].with_unit(*Explorer::browser_anchor(BrowserKind::Memos).unit());
    const auto saved = remembered.last;
    state->prepare<ExplorerState>(Explorer::browser_anchor(BrowserKind::Memos).unit());
    state->preserve(Explorer::browser_anchor(BrowserKind::Memos).unit(), std::move(remembered));
    auto services =
        std::make_shared<UiServices>(*queries, [] {}, default_color_scheme(), state, 100ms, 1s);
    TuiShell shell(
        {}, [] { return ftxui::text(""); }, [] {}, default_color_scheme(), services,
        BrowserPage::initial_location());
    auto page = std::dynamic_pointer_cast<BrowserPage>(shell.page());
    auto complete = [&] {
      return until([&] {
        if (runtime.take_pending_work().completion) runtime.process_completion();
        queries->resume_pending();
        if (!queries->loading()) page->reconcile_navigation();
        return !queries->loading();
      });
    };
    ASSERT_TRUE(complete());
    ASSERT_TRUE(page->OnEvent(ftxui::Event::ArrowRight));
    ASSERT_TRUE(page->OnEvent(ftxui::Event::Return));
    EXPECT_EQ(shell.navigation_manager()->current_location(), saved); // Not rejected while pending.
    ASSERT_TRUE(complete());
    EXPECT_EQ(shell.navigation_manager()->current_location().size(), 3u);
    EXPECT_EQ(page->active_browser(), BrowserKind::Memos);
    EXPECT_FALSE(queries->directory());
  }
  runtime.finish_requests();
}
