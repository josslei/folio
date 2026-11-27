# Relations, Commands and structured content

This document owns the meaning of Folio content representations. Record properties
are defined in [Records](records.md); [Ownership](ownership.md) owns Composition.
[Coverage](../development/plans/domain-integration.md) and
[syntax/interaction decisions](../development/plans/domain-decisions.md#content-syntax-and-propagation)
are separate from this conceptual specification. Examples below illustrate meaning,
not a finalized parser, serialized schema or current execution interface.

Command execution is defined once in the [Command System](../architecture/command-system.md).
This document owns content meaning and business history, not a second executor.

## Relations and operations

| Concept | Meaning |
| --- | --- |
| Ownership Relation | Persistent strong business relationship established by creation |
| Ref | Ordinary reference to Folio data |
| Link | External resource or address-oriented link |
| Command | Instruction understood and executable by Folio; content is one representation |
| Executed Domain Action | The operation that actually occurred |
| Content Representation | Written expression of these concepts inside a Record |

Domain Action does not mean Navigation Action, ErrorAction or an execution callback.
Action History is not Navigation History, MutationId, Mutation Evidence, Recovery
Journal or Git History. A Command can target other Records where operation, state,
Privacy and authorization permit, regardless of the origin's ability to own them.

For creation, Command and Ownership Relation are perspectives of one business
fact, governed by [Owner Authority](ownership.md#ownership-authority). Pending creation and established ownership are resolved meanings of the same
declaration, based on current/candidate content and authoritative state. A missing pending target does not by itself mean corruption.

## Execution and Action History

Successful execution consumes the pending executable meaning of an embedded
Command. It can become a persistent representation retaining relevant historical
facts. Reading, rendering, Catalog rebuilding, synchronization, ordinary Ref
resolution and reading historical Actions must never automatically execute Commands.
This preserves the runtime's no-automatic-Mutation-replay boundary.

Action History preserves meaningful business facts in relevant Record contexts,
not necessarily in a centralized global audit service. A Log may retain that a
TODO was completed at a particular time even if it is later reopened. A historical
fact is distinct from a live display of current state. Not every ordinary Mutation
needs a user-facing history entry.

Live ownership representations can reflect relevant child title/business-state
changes. Non-aliased title representations can follow titles; explicit user aliases
remain unchanged. Ordinary Refs and historical facts need not propagate every change.
Do not indiscriminately propagate bodies, properties or timestamps. Auxiliary path
maintenance has lower priority than identity-based resolution. Exact rules and
compound consistency belong to the design register.

## Drafts, Save and declaration resolution

An Owned Record creation intent inserted while editing its prospective Owner
belongs to the Owner Draft. Parsing, validation and previews do not create an
authoritative Child. Discard does not require deleting a Child created as a side
effect of drafting. Submit authoritative intent through the appropriate Save
Process.

Save business semantics can include parsing candidate content, resolving declarations,
determining additional Commands/resources, obtaining a Reservation, revalidating
state, executing coordinated authoritative changes and appropriate Catalog
publication. This is conceptual sequencing, not prescribed file-write order.
Storage-level Update/persistence must never trigger contained Commands via callbacks
or hooks. The saving Process explicitly interprets and invokes them.

| Resolved declaration state | Meaning |
| --- | --- |
| Creation not yet performed | Execute the applicable creation operation through the explicit saving Process |
| Creation performed and Ownership valid | Established Ownership; no repeat creation |
| Target exists but Ownership conflicts | Applicable error; existence alone does not prove successful creation/Ownership |
| Established Child unexpectedly missing | Applicable inconsistency/error handling, never automatic recreation |

Syntax alone does not establish which state applies. Resolve against relevant
authoritative state, preserving [Owner Authority](ownership.md#ownership-authority),
explicit Root, actual file existence and derived Catalog distinctions. Protect or
revalidate relevant state before creation to prevent duplicates/conflicts. Ordinary
parsing, loading, querying, checking, rebuilding, refreshing and synchronization
never implicitly execute declarations. Declaration representation, Save instruction
granularity, compound persistence order and Recovery remain scoped design work.

The [DF Implementation Design](../development/plans/domain-foundation-design.md#8-resolution-invalid-structures-and-df-save-policy)
records the implemented minimum declaration resolution/diagnostics and limited
Save policy: unsupported pending creation returns NotApplied and retains the Draft.
The minimum URI grammar uses the pinned Markdown parser; broader SC/SE syntax is not
finalized.

## Structured information

User-authored information uses fenced Markdown blocks:

````markdown
```folio::
sleep = 7.5 h
```

```folio::experiment::result
error_rate = 0.002
```
````

`folio::` denotes the root namespace and supports nested namespaces. Bare `folio`
is reserved for possible future use. Blocks contain structured information for
extraction/query; they do not create Records or require UUIDs/files. Their content
is not automatically Core Metadata. Value grammar, types, units, reserved keys,
validation and query semantics are maintained in the design register.

## URI references and Commands

Illustrative representations:

```markdown
[Research Notes](folio://document/example.md?id=UUID&rel=owned)
[Research Meeting](folio://event/example.toml?id=UUID&action=cancel)
```

The URI scheme is distinct from the structured-block namespace syntax. Internal
Record resolution uses UUID and Catalog, never the auxiliary URI path. Physical
moves may leave readable paths stale without invalidating resolution. Paths aid
use outside Folio and may be reconciled later through maintenance infrastructure;
ordinary relative filesystem links do not replace UUID identity.

Explicit aliases preserve user-selected text; non-aliased labels may follow target
titles. The working convention is non-alias behavior unless explicitly designated;
exact parameter spelling/default is in the design register. URI fragments address
Markdown sections without assigning heading UUIDs. Section anchors differ from the
Viewer's current explicit terminal-cell cursor addresses.

## Historical annotations

Machine-readable HTML comments can express historical/semantic annotations:

```markdown
[Prepare Slides](folio://todo/example.toml?id=UUID)
<!-- folio:action complete at=2026-11-27T14:32:00Z -->
```

The annotation records a fact rather than another pending executable Command.
Its exact grammar and preservation rules are separate specification work.

## Semantic Editing

Semantic Editing is the provisional name for an intelligent, IDE-like editing
experience: semantic diagnostics, ownership-aware changes, reference validation,
Record/Command completion, Composition and Privacy validation, interactive warnings,
and mapping content changes to Domain Mutations.

Direct semantic effects from editing/removing ownership representations and
warning/confirmation-based handling remain alternatives; no automatic cascade or
mandatory confirmation policy follows from this concept. Analysis responsibility,
communication timing, intermediate state and Apply boundaries belong to the
[editing decisions](../development/plans/domain-decisions.md#ownership-and-semantic-editing)
and [Application plan](../development/plans/application.md#semantic-editing-design-boundary).

## Folio-specific Semantic Parser

A reusable shared Parser recognizes Folio-specific semantic expressions and returns
their meaning in usable structured form, or appropriate typed Command IR where practical.
It does not submit that IR. It is deterministic, side-effect-free,
context-aware and source-aware, with stable diagnostic codes, exact UTF-8 byte
source ranges and available target identity sufficient for later content operations
and Semantic Editing. Callers may add the owning Record UUID and Body/Notes field
without making the Parser depend on Catalog or runtime state. Parsing
never executes Commands or mutates Records. Ownership is its first consumer,
not its exclusive purpose; no disposable Ownership-only parser is required.

Do not introduce a separate general semantic-interpretation layer solely for
layering. The Parser depends on neither Backend-private Catalog/Repository nor
runtime mechanisms. DF implements it in a shared content module under `lib/` and
uses the reviewed, pinned cmark adapter for Markdown recognition. Extend recognized
semantics incrementally rather than requiring every future grammar or Command at once.
Application, Storage and Maintenance boundaries retain the structured diagnostic;
they do not reduce it to a count or forward the raw Record content.
