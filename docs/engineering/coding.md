# Coding and maintenance conventions

**Status:** existing repository conventions, with check-only formatter and static-analysis configuration. Both humans and agents use these rules. Architecture-specific
requirements remain in their [contract owners](../architecture/principles.md).

## C++ conventions

Use standard C++20 without compiler extensions. Follow existing two-space indentation, `snake_case` functions and files, `PascalCase` test suites, and `folio::core` namespaces. Mechanical formatting is defined by `.clang-format`; selected correctness checks
are defined by `.clang-tidy`. Run `$validate` explicitly before committing; see
[harness coverage](harness.md#explicit-validation-command).

Prefer RAII, standard library facilities, explicit ownership and lifetimes, and composition over unnecessary inheritance. Avoid raw owning pointers. Keep public interfaces minimal and implementation details out of public headers where practical. Use English identifiers, comments, diagnostics, and error messages. Keep CMake target-based, with explicit dependency relationships and appropriate visibility.

## Namespaces and initialization

Use folio::core for domain models, folio::core::storage for Backend persistence,
folio::core::storage::codec for Storage serialization and
folio::core::storage::internal for Storage implementation/testing helpers.
Backend process implementation uses folio::application::internal. Do not mechanically
move namespaces to match directories. Core stays independent of presentation.

Call folio::core::ensure_sodium_initialized() before using libsodium in Core code.
Id::generate() already calls the shared one-time helper; avoid duplicate ID-generation
paths or custom randomness/cryptography.

## File organization and dependency visibility

Every top-level module owns include/ declarations and matching module-relative
src/ implementations. include/ does not mean public: lib/include/folio is shared;
app/include and server/include are role-private and have no folio/ wrapper.
Header-only declarations/templates need no empty source. Ordinary headers do not
live under src/; intentional colocated private helpers and test seams use internal/.
Use responsibility directories, not generic application/ wrappers in app/server.

Keep target-based CMake dependencies and implementation dependencies PRIVATE where
possible. Each target exports only its own permitted headers/shared requirements.
No production target receives another module's complete src/ include path; explicit
test-only access is different. Storage remains part of folio_backend, not its own
public library. See [runtime-role boundaries](../architecture/system.md#runtime-role-module-structure--implemented).

### Responsibility and module boundaries

Organize code by responsibility, ownership and demonstrated reuse. Decide what a
unit owns and what contract its consumers need before choosing its file or directory.

- Keep supporting state, options and configuration in the owning unit's API,
  preferably as nested types when the relationship is exclusive: `ListView::State`
  and `Drawer::Options`. Declaration ownership does not imply live-state ownership;
  an Explorer can own and preserve its `ListView::State`. Another class storing a
  value does not make that value an independent logic module.
- Keep helpers serving one implementation private in its source, usually in an
  anonymous namespace. Avoiding an include, making a function independently
  testable, or giving a helper a name alone does not justify a production interface.
- Extract an independent module when it has a distinct responsibility or a useful
  contract across independently implemented boundaries. State the concrete reason.
  `UiServices` is a contract between the composition root and UI construction
  factories; ColumnLayout arranges supplied elements independently of ListView.
- Review responsibilities before relocating files. Correcting a boundary can mean
  merging unnecessary interfaces, splitting mixed behavior, or changing the API.
  A new path alone does not fix coupling or ownership.
- Use consistent responsibility groups within a directory. Avoid leaving equivalent
  facilities loose beside classified groups or creating vague catch-all categories.
  A directory with one file is acceptable when its responsibility is useful and
  distinct; file count alone does not justify creating, filling or removing it.
  Backend launching fits connection establishment, so it shares `connection/`
  rather than defining a separate `startup/` group.
- Separate reusable Frontend capabilities from TUI policy. Connection and Backend
  startup, UI-independent access helpers, and shared time/timezone functionality
  belong under `frontend/`. Facilities shared across TUI contexts, such as
  Navigation and State Preservation, belong under `tui/logic/`. Page-specific
  behavior stays with its Page under `tui/pages/`, including query controllers,
  browsing models, view/reload policy, state and controls. Nonvisual behavior,
  implementation size, session lifetime or construction by Shell does not make a
  unit shared infrastructure. A Page may use separate supporting classes without
  moving their responsibilities outside its directory.
  Frontend owns interface-independent execution as well as reusable operations;
  use its existing request/completion APIs rather than wrapping each UI call in
  another controller or job manager. Keep only the consumer's pending intention,
  result applicability and display state with that consumer.
- Distinguish UI components from layouts by their contract. Components provide
  coherent presentation or interaction, such as ListView, Drawer and Alert.
  Layouts arrange or materialize supplied elements, such as ColumnLayout and
  VirtualRows, without domain semantics, navigation or interaction policy.
  Components can use layouts internally. Private geometry should remain private
  unless it has an independently useful arrangement contract.
- Treat mode diagrams as collaboration, not directory trees. View and Edit may
  have different presentation and interaction under one Page owner, while both
  compose reusable controls from `tui/components/`. Sharing between that Page's
  modes alone does not make Record-specific behavior a generic component. Keep
  such behavior with the Page and extract only demonstrated responsibilities;
  do not create empty mode classes or require Edit to inherit from View.

Keep the UI's content and semantic behavior with its owner: ListView supplies
header/row content and handles list interaction while ColumnLayout handles column
geometry. RecordPadPage supplies metadata and declares navigation while Drawer owns
panel presentation and local interaction. These are responsibility separations,
not a requirement for extra UI layers or a one-to-one match with the component tree.

The [Frontend/TUI architecture](../architecture/system.md#frontend-and-tui-organization)
owns the current directory categories and concrete lifecycle boundaries. Record
new structural decisions and their rationale there; link to these conventions
rather than copying the style rules into another guide.

## Code documentation

Put correct-use facts near interfaces, including private ones: inputs/results,
preconditions, ownership, lifetime, execution-thread requirements, side effects and
failure semantics. Explain non-obvious implementation choices near the code.
Cross-module rationale and detailed contracts belong in linked documentation;
do not duplicate full designs in headers or comment obvious statements.

Use `///` immediately above declarations for API documentation, including private
interfaces. Use ordinary `//` comments for implementation rationale and consecutive
`//` lines for longer explanations; avoid decorative banners. Add Doxygen tags
such as `@param`, `@return`, `@pre` and `@throws` only when they clarify a contract,
not as mandatory boilerplate. Inline field comments may remain `//`. Existing
useful comments need not be rewritten solely to change their delimiter.

Describe current guarantees accurately. Deferred capabilities need traceable TODOs,
not comments implying they exist. Tests provide evidence rather than replace a
written contract. For priorities and the human/agent distinction, see the
[cleanup plan](../development/documentation-harness-plan.md#code-documentation-and-enforcement).

### TODO classification

Give actionable TODOs a stable identifier, a work category, a status and a concrete
completion condition in their owning plan. Source comments may link to that entry
rather than duplicate it. Keep existing identifiers; classify older entries when
reviewing them rather than renumbering or performing an unrelated repository sweep.

| Category | Meaning |
| --- | --- |
| Defect | Confirmed incorrect implemented behavior; state the observable failure and urgency. |
| Required functionality | Missing behavior necessary to complete an agreed feature; not an optional improvement. State the feature or action it must precede. |
| Future improvement | Optional enhancement or optimization that does not block the agreed feature. State what would justify taking it up. |

Category is separate from status: a TODO may need a design decision, be ready for
implementation, or be blocked by another identified task. Required functionality
for a future Editor is not automatically urgent for the current Viewer. Use an
explicit gate such as “before Viewer delivery” or “before exposing Refresh,” not
only “deferred.” Plans and TODO priority do not authorize implementation.

## Workflow

Inspect relevant code and conventions before editing. Keep changes focused on the request; avoid unrelated features and refactoring. For nontrivial work, briefly explain the approach before implementation. Resolve ordinary implementation decisions using existing conventions without requiring routine approval. Preserve backward compatibility where applicable unless a breaking change is requested. Report what changed, what was actually verified, and any verification limitations.

Inspect the relevant module instructions and contracts before editing. Resolve
ordinary implementation details using established conventions; ask about unresolved
product/design choices rather than silently freezing them. A phase plan is not
authorization to implement later work.

## Documentation and change review

Keep one authoritative contract per topic; summaries link to it. Update affected
README/guides when behavior, architecture or commands change. Keep long implementation
explanations outside AGENTS.md. Preserve existing user edits and staging, including
during structural refactors. Exclude generated build output from version control.
If a commit message or PR description is requested, use concise imperative subjects
and explain concrete behavior plus actual verification. Include terminal output
or screenshots where useful for TUI changes. Root authorization restrictions apply.

## Development report retention

Persist a report only for a concrete review, evidence or completion purpose;
prefer updating the authoritative document. Requirements belong in canonical
architecture/domain/contracts, decisions in the decision register, unfinished work
in the existing owning plan's Backlog/TODO mechanism, and current progress in status
and active plans. At meaningful checkpoints, record unresolved work and resumption
context there so an interrupted Agent session can be recovered without its chat.

Temporary implementation, consultation, audit, corrective, verification and handover
reports last only while their work/review is active. At Work Package closure,
migrate unique approved decisions and open obligations, preserve their identifiers,
update references, then consolidate/delete superseded reports. Normally retain at
most one concise completion/acceptance record per significant completed Work Package;
do not create reports for every increment, minor task or Agent response.

Retain an exceptional report only for substantial unique evidence that cannot
reasonably live in existing documentation, with a stated reason. Historical links
or prior existence alone are not reasons; do not create an archive directory.
Before deletion, inspect contents and references and check Git history. Untracked
or uncommitted material may have no recoverable copy: migrate durable information
first. Do not rewrite history or delete canonical documents/plans/Backlog entries.

## Enforcement

Formatting and selected static-analysis checks are configured in the
[harness](harness.md); analyzer findings and toolchain compatibility still require
verification. CMake already expresses role/visibility boundaries;
compilation and tests supply partial enforcement. Ownership, failure semantics and
design intent still require review. Do not infer that every existing code pattern
is an approved convention, or mix broad formatting changes into semantic cleanup.
