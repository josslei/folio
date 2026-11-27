# Ownership and Composition

**Declaration of Ownership is the Declaration of Existence.** Ownership is not an
ordinary relationship attached to two independently created Records. Command and
Relationship are perspectives of the same business fact: an Owner creates a Record,
and the created Record belongs to that Owner. A pending creation declaration and an
established ownership declaration after execution are distinct. There is no separate
creation-context authority. All Records
can be created under conceptual Folio Root, written `folio::`. This Root is not
a fabricated Entry UUID or a physical directory.

The instance ownership graph is a rooted, acyclic tree: every Record has one
Owner, either Root or a permitted Record. No arbitrary global two-level limit
applies. The tree need not be fully materialized in memory. Record Type and tree
position are separate concepts.

Ownership is independent of Directory membership, file placement, Views,
Navigation, process/repository ownership and Edit Lock ownership.
[Record categories](records.md) and [Relations/Commands](content.md) use this definition.
Coverage and open decisions live in the [integration plan](../development/plans/domain-integration.md)
and [design register](../development/plans/domain-decisions.md#ownership-and-semantic-editing).

## Ownership authority

A Record's own authoritative file determines its actual existence. Neither a
Catalog entry nor an owning declaration alone establishes the corresponding
Record's physical existence.

For a Record-owned Record, the Ownership Declaration in the Owner's content is
the authoritative source of non-root Ownership. Child-side Owner information is
derived and non-authoritative; do not persist it redundantly without a concrete
benefit. There is no separate authoritative Children List. Joint Authority and
Child-only Authority are rejected.

Root is virtual, without an independent UUID or authoritative file. A Root-owned
Record explicitly declares Root Ownership in its own authoritative file. Missing
non-root declarations never imply Root Ownership: a Record with neither valid
ownership nor an explicit Root declaration is invalid or exceptional and must not
be automatically promoted to Root. Exact serialization is separate specification work.

The [DF Implementation Design](../development/plans/domain-foundation-design.md#7-minimum-persistence-and-semantic-grammar)
records the implemented concrete Root serialization and unified Ownership
Declaration spelling. This document owns the confirmed authority semantics; the
implementation document owns the current persistence and Parser subset.

## Structural invariants

Every existing Record has exactly one valid ownership status: explicit Root
Ownership, or one declaration by a permissible Owner Record. Missing declarations,
conflicting Root/non-root ownership, multiple owning declarations for one UUID,
invalid Composition, self-ownership and cycles violate the rooted-tree invariants.
Duplicate authoritative declarations are invalid even within the same Owner's
content; additional references use ordinary Refs. UUID, not Title, establishes
identity. Independent creation declarations with equal Titles can create distinct UUIDs.

A pending owning declaration may express a Creation Command whose target does not
yet exist. This differs from an established declaration whose previously existing
target is missing. Parsing, reading, reconstruction and synchronization never
execute or replay Commands. No automatic recreation policy follows from a missing
established target; operation, Recovery and synchronization design own its handling.
One Ownership Declaration syntax has context-resolved pending/established meaning;
syntax never tracks creation execution progress.

## Composition Schema

Composition Schema is a static Type-level rule graph, distinct from the instance
Ownership Tree. Rules belong in shared Core, without Backend-private Catalog or
Storage dependencies. Use a centralized compile-time-defined representation; a
constexpr table or similarly simple static form is preferred to complex
metaprogramming. Queries use meaningful Owner/Record Types rather than numeric
indices, supporting permission checks and permitted Child Types. Open permissions
remain unresolved rather than being silently converted into confirmed rules.

Composition determines valid creation and ownership, not the scope of all Commands.
The consolidated matrix is:

| Owner | Log | Document | TODO | Event | Habit |
| --- | --- | --- | --- | --- | --- |
| Root | Allowed | Allowed | Allowed | Allowed | Allowed |
| Log | Forbidden | Allowed | Allowed | Allowed | Allowed |
| Document | Forbidden | Allowed | Allowed | Allowed | Allowed |
| TODO | Forbidden | Forbidden | Forbidden | Forbidden | Forbidden |
| Event | Forbidden | Allowed | Allowed | Forbidden | Forbidden |
| Habit | Forbidden | See register | See register | See register | See register |

The Habit row's unresolved permissions and leaf candidate are maintained in the
[decision register](../development/plans/domain-decisions.md#ownership-and-semantic-editing).
Type-level permission never overrides instance acyclicity or Privacy constraints.

Command validity separately considers Composition for creation, target operation
applicability, target state transition validity, and Privacy/authorization. A TODO
cannot own an Event but may request a valid operation against an existing Event.
Reuse the shared [Command System](../architecture/command-system.md), rather than
an owner-local execution system. Draft and Save resolution follow the
[content contract](content.md#drafts-save-and-declaration-resolution); target existence
alone does not prove the intended creation and Ownership were established.

## Extraction and removal

Extract Subtree moves the selected owned subtree to Root ownership while retaining
all Record identities, its internal ownership relationships, physical locations
and applicable Privacy restrictions. Extraction must not automatically declassify
data. This does not authorize unrestricted arbitrary reparenting.

Strong Ownership means removing an Owner must account for descendants. Extraction
can preserve selected subtrees before removal. [Lifecycle](lifecycle.md) defines
the distinction between business cancellation and deletion. Previous-Owner
representation treatment and compound retention/recovery rules are maintained in
the decision register, not inferred from single-file atomic writes.

## Privacy boundary

Privacy remains Normal, Protected and Hidden. The general ownership direction is
that a descendant cannot be more publicly accessible than an ancestor. Complete
compatibility and representation rules must be designed with Vault/encryption;
this direction is not a complete compatibility matrix.

A less-private Owner's content, title/path propagation, references and historical
annotations must not expose more-private information merely because it is hidden
by a UI. Sensitive plaintext in a Normal file is still plaintext. The
[Vault plan](../development/plans/vault.md#ownership-and-cross-privacy-design)
retains security constraints and the candidate Hidden ownership restriction.
