# Ownership and Composition

Ownership is a persistent business Relation. Creation is an operation that
establishes Owner; there is no separate creation-context authority. All Records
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

## Composition Schema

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
Reuse system-level mutation handling rather than an owner-local execution system.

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
