# Relations, Commands and structured content

This document owns the meaning of Folio content representations. Record properties
are defined in [Records](records.md); [Ownership](ownership.md) owns Composition.
[Coverage](../development/plans/domain-integration.md) and
[syntax/interaction decisions](../development/plans/domain-decisions.md#content-syntax-and-propagation)
are separate from this conceptual specification. Examples below illustrate meaning,
not a finalized parser, serialized schema or current execution interface.

## Relations and operations

| Concept | Meaning |
| --- | --- |
| Ownership Relation | Persistent strong business relationship established by creation |
| Ref | Ordinary reference to Folio data |
| Link | External resource or address-oriented link |
| Command | Request for a system-level operation |
| Executed Domain Action | The operation that actually occurred |
| Content Representation | Written expression of these concepts inside a Record |

Domain Action does not mean Navigation Action, ErrorAction or an execution callback.
Action History is not Navigation History, MutationId, Mutation Evidence, Recovery
Journal or Git History. A Command can target other Records where operation, state,
Privacy and authorization permit, regardless of the origin's ability to own them.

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
