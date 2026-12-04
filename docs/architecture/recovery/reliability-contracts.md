# Reliability Contract Model

**Status:** agreed conceptual foundation from 2026-11-28, revised for parameterized
specifications on 2026-11-29. This is the canonical mathematical model within the
[Recovery System](README.md). The [concrete Catalog](catalog/README.md) is a separate
specification artifact whose declaration/application syntax is selected in E-I–E-III;
specific unresolved applications remain explicit. Existing
API/execution/persistence/lifecycle guarantees retain their strength. Examples
below are illustrative, not new product guarantees. NR-Core implementation has
not started; the [Recovery plan](../../development/plans/recovery.md) owns delivery.

## Terminology and authority

| Term | Meaning |
| --- | --- |
| Reliability Contract (RC) | One specification entry organizing semantically related Obligation declarations |
| Instantiated Obligation | Fundamental responsibility unit $(P,C_{\mathrm{act}},G)$ |
| Parameterized Obligation | Declared family $O(x)$ of instantiated Obligations over an admissible Parameter Space |
| Parameter Space | Set of admissible semantic objects, instances or contexts for a specification |
| Participant | Responsible role, potentially spanning successive runtime instances |
| Instantiated Assumption | History Predicate restricting applicability |
| Parameterized Assumption | Reusable family of instantiated Assumptions |
| Assumption Extension | Set of Histories satisfying an instantiated Assumption |
| Activation Condition | Prefix Predicate determining activation at a State position |
| Guarantee | Required constraint on modeled Execution History for an activation |
| Reliability Contract Model | Conceptual and formal semantics defined here |
| Reliability Contract Catalog | Organized collection of RC declarations |

RCs are API semantics and may express safety, liveness and other constraints.
They are not restricted to Recovery or Safety. Declarations, their parameter
instances, actual histories and available evidence must remain distinct.

## Execution history

Let $\mathcal H$ denote the space of modeled Execution Histories:

$$
h=(s_0,e_1,s_1,e_2,s_2,\ldots),\qquad h\in\mathcal H.
$$

$s_i$ is a system State; $e_i$ is an Event associated with the transition to
$s_i$. $\mathcal I(h)$ is the set of valid **State positions** of $h$.
$i\in\mathcal I(h)$ primarily identifies $s_i$, not an Event, Record, Operation
or independent responsibility-instance identifier. An Event occurrence differs
from its subject; multiple occurrences may concern the same subject.

Define the finite History Prefix ending at $s_i$:

$$
h_{\leq i}:=(s_0,e_1,s_1,\ldots,e_i,s_i),\qquad
h_{\leq0}=(s_0).
$$

The History Prefix Space is

$$
\mathcal H_{\mathrm{prefix}}
:=\{h_{\leq i}\mid h\in\mathcal H,\ i\in\mathcal I(h)\}.
$$

Histories are theoretical objects; Folio need not observe, record or persist an
entire History. Actual History and available evidence are distinct. Precise
complete finite/infinite History semantics and incomplete observed executions
remain open, particularly for liveness verification.

## Parameter Spaces

A specification may use an admissible Parameter Space $X$. A value $x\in X$
is a semantic object, instance or context needed by that specification.
Different specifications may use $X,Y,Z$ with no required equality, disjointness
or structural relationship; there is no universal Parameter Space.

Examples include Record, information, Operation or runtime instances, communication
exchanges, storage environments and composite semantic contexts. A domain may
itself be a Cartesian Product or another appropriate set. Use a single set-valued
domain where possible rather than unnecessary multi-argument notation.

Business Identity and specification instance need not coincide. Two Operations
concerning one Record UUID may have $x_1\ne x_2$. Concrete specifications define
what their instances mean; there is no universal Record/Operation/Information
Instance definition. Parameter values require no allocated runtime object,
persisted identity or UUID.

### Parameterless specifications

Use the Singleton Parameter Space

$$
\mathbf1:=\{\ast\}.
$$

There is exactly one instance; omit its dummy parameter in ordinary notation and
concrete representation. Do not use $\varnothing$: universal quantification over
an empty domain evaluates no instances and is vacuous.
$\varnothing\ne\{\ast\}$.

## Obligation

The fundamental instantiated unit remains the homogeneous 3-tuple

$$
\boxed{O=(P,C_{\mathrm{act}},G)}.
$$

Assumptions, parameter bindings, symbolic IDs, discharge conditions and mechanisms
are not extra tuple components. Declaration identity and parameter instantiation
identify specifications; they are not additional responsibility predicates.

### Participant

Let $\mathsf{Part}$ be the space of modeled Participants; $P\in\mathsf{Part}$.
Participants can be Folio, Backend, Frontends or internal components at suitable
boundaries. A role need not denote one runtime instance: a responsibility may
span successive instances where its contract requires. Responsibilities need not
be exclusive; several Participants may owe overlapping duties concerning the
same information, Operation or authoritative effect.

### Activation Condition

An instantiated Activation Condition is

$$
C_{\mathrm{act}}:\mathcal H_{\mathrm{prefix}}\to\{0,1\}.
$$

At State position $i$, activation occurs iff
$C_{\mathrm{act}}(h_{\leq i})=1$. The Predicate depends only on that finite Prefix,
including expressible Events, States, subjects and facts, never future Events.

### Guarantee

An instantiated Guarantee is evaluated as

$$
G(P,h,i)\in\{0,1\},\qquad i\in\mathcal I(h).
$$

It determines fulfillment of the responsibility activated at State position $i$
in $h$. It may constrain activation State, earlier/subsequent Events or States,
intervals, invariants, eventual behavior and other History properties. It is not
restricted to preserving previous States. For illustration only:

$$
G(P,h,i)\iff
\exists j\in\mathcal I(h):
\bigl(j\geq i\land\operatorname{Completed}(P,h,j)\bigr).
$$

Here $\operatorname{Completed}$ is an illustrative completion Predicate, not a
universal Folio completion requirement. No separate Safety, Liveness,
Preservation or Completion Obligation types follow.

### Unqualified satisfaction

For an instantiated $O=(P,C_{\mathrm{act}},G)$:

$$
\boxed{h\models O\iff
\forall i\in\mathcal I(h):
\bigl(C_{\mathrm{act}}(h_{\leq i})\Rightarrow G(P,h,i)\bigr)}.
$$

Every activation satisfies its Guarantee. Assumption applicability is separate;
this instantiated definition is unchanged.

## Parameterized Obligation

A declared Parameterized Obligation $O$ over $X$ is a family

$$
O(x)=\bigl(P(x),C_{\mathrm{act}}(x),G(x)\bigr),\qquad x\in X,
$$

where

$$
P(x)\in\mathsf{Part},\qquad
C_{\mathrm{act}}(x):\mathcal H_{\mathrm{prefix}}\to\{0,1\},
$$

and $G(x)(P(x),h,i)\in\{0,1\}$ for valid $h,i$.
For fixed $x$, $O(x)$ is an ordinary instantiated Obligation. A fixed Participant
permits $O(x)=(P,C_{\mathrm{act}}(x),G(x))$.

### Parameter binding

Quantification and instantiation bind $x$; Activation does not extract or return
arguments. For fixed $x$, $C_{\mathrm{act}}(x)(h_{\leq i})$ only determines whether
the corresponding responsibility activates at $i$. No universal Argument
Extraction Mapping is needed.

### Unqualified satisfaction of a declaration

$$
\boxed{h\models O\iff\forall x\in X:\ h\models O(x)}.
$$

Equivalently,

$$
h\models O\iff
\forall x\in X,\ \forall i\in\mathcal I(h):
\bigl(C_{\mathrm{act}}(x)(h_{\leq i})
\Rightarrow G(x)(P(x),h,i)\bigr).
$$

Here $O$ is the declaration and $O(x)$ its instance. The dimensions $x\in X$
and $i\in\mathcal I(h)$ differ: the former selects a semantic instance; the
latter selects a State position at which it may activate. Several positions may
activate one $x$; several $x$ values may concern one business Identity.
If activations need independently scoped Assumptions, concrete specifications
may distinguish them through their Parameter Space, for example Operation
Instances rather than persistent Record Identities. No universally prescribed
business-object parameter or new runtime identity is required.

## Assumption and Assumption Extension

### Instantiated Assumption

An instantiated Assumption is a Predicate over complete modeled Histories:

$$
p:\mathcal H\to\{0,1\}.
$$

Its Extension and satisfaction are

$$
\boxed{\llbracket p\rrbracket:=\{h\in\mathcal H\mid p(h)=1\}
\subseteq\mathcal H},\qquad
h\models p\iff h\in\llbracket p\rrbracket.
$$

The Predicate and its Extension (a set of Histories) are not interchangeable.

### Parameterized Assumption

A reusable declaration over $X$ has the form

$$
\boxed{a:X\to(\mathcal H\to\{0,1\})}.
$$

For $x\in X$, $a(x):\mathcal H\to\{0,1\}$ is an instantiated Assumption,
evaluated by $a(x)(h)$. Its Extension is

$$
\boxed{\llbracket a(x)\rrbracket
=\{h\in\mathcal H\mid a(x)(h)=1\}}.
$$

Equivalently define $A:X\to\mathcal P(\mathcal H)$ by
$A(x):=\llbracket a(x)\rrbracket$, where $\mathcal P(\mathcal H)$ is the power
set. These are equivalent predicate-valued/set-valued descriptions, not separate
independently maintained specification objects.

### Global nature and independent domains

Parameterization scopes the semantic subject/context, not necessarily time. An
Assumption may constrain the entire History, including after activation; it is
not limited to a State, Event, Prefix or fixed interval. Its instantiated
Extension remains a subset of $\mathcal H$, not a generic Participant-History-
Position tuple space. Do not adopt $a(P,h,i)$ as the fundamental definition.
A particular domain may explicitly include Participants, States or positions
where needed, but not every Assumption must accept them.

Different declarations may use independently defined domains:

$$
a:X\to(\mathcal H\to\{0,1\}),\qquad
b:Y\to(\mathcal H\to\{0,1\}),\qquad
c:Z\to(\mathcal H\to\{0,1\}).
$$

An Assumption need not know its using Obligation's internal structure or
Activation. Parameterless Assumptions use $\mathbf1$ or the original notation
$a:\mathcal H\to\{0,1\}$.

## Assumption versus Activation Condition

An Assumption restricts the **domain of responsibility**; Activation determines
its **instances within that domain**. Both may be logical antecedents, but have
distinct specification roles. Assumptions may use complete History; Activation
uses finite Prefixes only. Their distinction has semantic and practical value
even where equivalent logical Predicates could be constructed.

Assumptions must not circularly exclude failures the Participant owes prevention.
One failing Assumption grants no unrestricted permission and does not eliminate
independently applicable Obligations. Parameterization solves applicability
granularity, not the correctness of concrete parameter choices or Assignments.

## Assumption Assignment

Assumptions are independent reusable declarations, not inherently owned by one
RC or Obligation. Assignment specifies instantiated Assumptions, including their
parameter applications where necessary.

### Assignment of instantiated Assumptions

Let $\mathcal A_{\mathrm{inst}}$ be the collection of instantiated Assumptions
from declarations, and $\mathcal O_{\mathrm{inst}}$ the collection of individually
identifiable instantiated Obligation specifications. Define

$$
\boxed{\alpha:\mathcal O_{\mathrm{inst}}
\to\mathcal P(\mathcal A_{\mathrm{inst}})},\qquad
\alpha(O(x))\subseteq\mathcal A_{\mathrm{inst}}.
$$

Assignment remains external to the tuple and conjunctive. The power set is
$\mathcal P(\mathcal A_{\mathrm{inst}})$, not an independently introduced domain.

### Parameter applications

For $a:X\to(\mathcal H\to\{0,1\})$ and $O$ over $X$, an Assignment can be

$$
\alpha(O(x))=\{a(x)\}.
$$

$x$ is bound by the specification; $a(x)$ is the assigned History Predicate.
For $a$ over $X$, $b$ over $Y$ and parameterless $c$, an Obligation over $X\times Y$
may instead declare

$$
\alpha(O((x,y)))=\{a(x),b(y),c\},\qquad(x,y)\in X\times Y.
$$

These ordinary applications supply bindings; no additional universal Argument
Binding/Extraction Mapping is needed. Every application must be well-defined,
with arguments in the declared domain. Concrete documents may need binding
notation, but no separate semantic mapping beyond Assignment follows.

### Specification identity

$\alpha(O(x))$ refers to a **declared specification instance**. Two distinct
declarations with extensionally equal Participant/Activation/Guarantee tuples
may have different Assignments. Do not collapse them through equality of those
tuples: declaration identity plus parameter instantiation distinguishes them.
This clarifies the Assignment domain without changing the tuple or requiring
runtime identifiers.

General non-conjunctive Assignment remains open. There are no mandatory RC-wide
Assumptions, binding graph, parameter registry or namespace inheritance rules.

## Applicability Domain

For each instantiated Obligation:

$$
\boxed{\mathcal D_{O(x)}:=
\bigcap_{p\in\alpha(O(x))}\llbracket p\rrbracket},\qquad
\mathcal D_{O(x)}\subseteq\mathcal H.
$$

$$
\alpha(O(x))=\varnothing\Rightarrow\mathcal D_{O(x)}=\mathcal H.
$$

An empty Assignment, a parameterless specification and an empty Parameter Space
are different concepts. Applicability is instance-specific. Do not intersect
applicability over every $x$: that would reintroduce the original granularity
problem by letting one instance's Assumption failure exempt others.

## Qualified Obligation satisfaction

### Instantiated Obligation

For fixed $x$:

$$
\boxed{h\models_\alpha O(x)\iff
\bigl(h\in\mathcal D_{O(x)}\Rightarrow h\models O(x)\bigr)}.
$$

Equivalently,

$$
h\models_\alpha O(x)\iff
\left[h\in\mathcal D_{O(x)}\Rightarrow
\left(\forall i\in\mathcal I(h):
C_{\mathrm{act}}(x)(h_{\leq i})\Rightarrow G(x)(P(x),h,i)\right)\right].
$$

### Parameterized Obligation

$$
\boxed{h\models_\alpha O\iff\forall x\in X:\ h\models_\alpha O(x)}.
$$

The central revised definition is equivalently

$$
h\models_\alpha O\iff
\forall x\in X,\ \forall i\in\mathcal I(h):
\boxed{\bigl(h\in\mathcal D_{O(x)}\land
C_{\mathrm{act}}(x)(h_{\leq i})\bigr)
\Rightarrow G(x)(P(x),h,i)}.
$$

Expanding Assignment:

$$
h\models_\alpha O\iff
\forall x\in X,\ \forall i\in\mathcal I(h):
\left(\left[\bigwedge_{p\in\alpha(O(x))}p(h)\right]
\land C_{\mathrm{act}}(x)(h_{\leq i})\right)
\Rightarrow G(x)(P(x),h,i).
$$

An empty conjunction is true. Parameter quantification stays outside each
instance's applicability implication.

### Interpretation and fulfillment

For each admissible instance, determine applicability and activation positions,
then require its Guarantee at every applicable activation. This is semantic,
not a runtime algorithm: Folio need not enumerate every parameter or inspect
complete histories.

At a particular instance/State position distinguish **Out of Scope**, **Not
Activated**, **Fulfilled** and **Violated**. Vacuous qualified satisfaction outside
scope does not establish actual Guarantee fulfillment; nonactivation does not
establish undertaken-and-fulfilled responsibility. Insufficient evidence and
incomplete observations are verification concerns, not additional truth values.

An Assumption failure is not responsibility discharge. For a fixed instance,
$h\notin\mathcal D_{O(x)}$ makes the qualified implication vacuous; it does not
establish any discharge event or authorize deletion or authoritative mutation.
Independent Obligations may remain applicable. Concrete discharge conditions are
history properties specified by the relevant contracts, not a new mathematical
object or component of the Obligation tuple. See [Authoritative Recovery boundaries](README.md#applicability-and-discharge).

## Illustrative granularity correction

This example is not a normative Folio RC. Let $X$ contain protected information
instances, $a:X\to(\mathcal H\to\{0,1\})$, and
$\alpha(O(x))=\{a(x)\}$. For a History $h$ and distinct $x_1,x_2\in X$, suppose

$$
a(x_1)(h)=1,\qquad a(x_2)(h)=0.
$$

Then

$$
h\in\mathcal D_{O(x_1)},\qquad h\notin\mathcal D_{O(x_2)}.
$$

An applicable violation concerning $x_1$ is not hidden by unrelated loss/failure
concerning $x_2$. These may be different Records or different Operation/information
instances concerning one persistent Identity. Parameterization does not excuse
every earlier activation because a later failure affects the same $x$; choose
sufficiently precise instances and concrete Predicates to express those distinctions.

## Reliability Contract and Catalog

An RC contains one or more semantically related Obligation **declarations**:

$$
\boxed{RC=\{O_1,\ldots,O_n\}},\qquad n\geq1.
$$

Each $O_k$ may have its own domain, Participant, Activation, Assumptions and
Applicability Domains. Parameterless declarations use the singleton case. RC
organization implies neither inheritance nor common applicability. Its meaning is

$$
\boxed{h\models_\alpha RC\iff
\bigwedge_{O\in RC}h\models_\alpha O}.
$$

Each declaration already quantifies over its domain; no shared RC parameterization
mechanism is required. The organized Catalog and its satisfaction are

$$
\mathcal C=\{RC_1,\ldots,RC_m\},\qquad
\boxed{h\models_\alpha\mathcal C\iff
\bigwedge_{RC\in\mathcal C}h\models_\alpha RC}.
$$

A finite Catalog of declarations can specify arbitrarily many or infinitely many
instances. It is not an enumeration of instances, Backend service or MetadataCatalog.

### Derived Assumption information

For a collection $S$ of instantiated Obligation specifications:

$$
\mathcal A_{\mathrm{used}}(S)=\bigcup_{O'\in S}\alpha(O'),
$$

and, for nonempty $S$,

$$
\mathcal A_{\mathrm{common}}(S)=\bigcap_{O'\in S}\alpha(O').
$$

Declaration-level queries may derive referenced Assumption declarations, but
shared declaration references need not have equal applications or Extensions:
$a(x_1)$ and $a(x_2)$ may differ. Neither Used nor Common information establishes
an independent conjunction limiting the whole RC. Derive queries; do not maintain
duplicate authoritative indexes.

## Implementation satisfaction

Let $M$ denote an implementation and $\mathcal H_M\subseteq\mathcal H$ its possible
modeled Histories.

### Instantiated Obligation

$$
\boxed{M\models_\alpha O(x)\iff
\forall h\in\mathcal H_M:\ h\models_\alpha O(x)}.
$$

Equivalently,

$$
M\models_\alpha O(x)\iff
\forall h\in\mathcal H_M\cap\mathcal D_{O(x)}:\ h\models O(x).
$$

### Parameterized Obligation

$$
\boxed{M\models_\alpha O\iff
\forall x\in X:\ M\models_\alpha O(x)}.
$$

Equivalently,

$$
M\models_\alpha O\iff
\forall h\in\mathcal H_M:\ h\models_\alpha O,
$$

or in applicability-domain form,

$$
M\models_\alpha O\iff
\forall x\in X,\ \forall h\in\mathcal H_M\cap\mathcal D_{O(x)}:
\ h\models O(x).
$$

Fully expanded:

$$
M\models_\alpha O\iff
\forall x\in X,\ \forall h\in\mathcal H_M,\ \forall i\in\mathcal I(h):
\bigl(h\in\mathcal D_{O(x)}\land C_{\mathrm{act}}(x)(h_{\leq i})\bigr)
\Rightarrow G(x)(P(x),h,i).
$$

Do not move applicability outside parameter quantification.

### RC and Catalog satisfaction

$$
\boxed{M\models_\alpha RC\iff\bigwedge_{O\in RC}M\models_\alpha O},
$$

$$
\boxed{M\models_\alpha\mathcal C\iff
\bigwedge_{RC\in\mathcal C}M\models_\alpha RC}.
$$

Implementation Satisfaction is universal; a finite passing test suite supplies
evidence, not proof of universal satisfaction.

## Implementation refinement

RCs specify required responsibilities, not exhaustive implementation behavior.
An implementation may strengthen but must not weaken established guarantees.
For sets of provided properties, for Guarantee Predicates over a common semantic
domain, and for permitted Histories under the same applicable conditions,
respectively:

$$
G_{\mathrm{contract}}\subseteq G_{\mathrm{actual}},\qquad
G_{\mathrm{actual}}\Rightarrow G_{\mathrm{contract}},\qquad
\mathcal H_{\mathrm{actual}}\subseteq\mathcal H_{\mathrm{contract}}.
$$

Apply comparisons at the appropriate instantiated/parameterized level. Stronger
Assumptions cannot justify excluding previously covered Histories. Additional
behavior must satisfy all applicable RCs; clients rely on declared guarantees,
not incidental stronger behavior. No general refinement theory for changed domains,
Activation Conditions or Assignments is established here.

## Backward compatibility

For an original $O_0=(P,C_{\mathrm{act}},G)$ and $p:\mathcal H\to\{0,1\}$, define
over $\mathbf1=\{\ast\}$:

$$
O(\ast):=O_0,\qquad a(\ast):=p.
$$

Under the corresponding Assignment,

$$
\forall x\in\mathbf1:\ h\models_\alpha O(x)
\iff h\models_\alpha O_0.
$$

Thus original instantiated Obligation, Extension, Applicability Domain and
Satisfaction semantics are preserved. The revision extends expressible families,
not underlying instantiated responsibility logic. Empty domain quantification
would not provide this equivalence.

## RC design guidelines

Choose domains for the actual subjects/instances constrained. Assign each
Assumption at the scope of the relevant responsibility; unrelated failure must
not exempt it. Parameterization alone does not validate a concrete predicate.

Assumptions must be independently definable; a using Obligation supplies an
appropriate application. Where actual applicability boundaries differ, consider
separate safety and liveness Obligations so external liveness conditions do not
exempt independent preservation. This is a design guideline, not a mandatory
split or mathematical axiom. See [assignment guidance](catalog/README.md#assignment-design-guidelines).

Review activation coverage: can the Participant avoid activation while performing
effects contrary to intended guarantees? Add concrete obligations when needed.
The model requires neither activation of every Obligation nor a coverage axiom
or mandatory establishment/preservation/fulfillment decomposition.

Durable completion uses ordinary Obligations with operation-specific Activation
and future-state Guarantees under applicable Assumptions. No distinct Commitment
object, universal Commit Point or Completion Obligation type is required.

Parameters are specification abstractions, not prescribed journals, persisted
Action Plans, transaction boundaries, runtime bindings, recovery scheduling/engines
or Editor persistence mechanisms. Recovery implementation is separate.

## Specification engineering

YAML remains canonical for concrete RCs/Assumptions; Markdown owns this model and
explanations. Hierarchical globally unique Symbolic IDs distinguish declaration
categories without logical namespace inheritance. Natural-language predicate
objects retain `all_of`, inclusive `any_of`, `not` and optional local names.
Assumption Assignment remains conjunctive and external to the tuple.

Parameterized Assumption and Obligation declarations use `parameter_space.name`,
local `parameter_space.symbol` and normative `parameter_space.domain`, separately
from an Assumption's predicate-valued `definition`. Parameterless declarations omit
`parameter_space` and retain singleton semantics. E-I–E-III in the
[Catalog conventions](catalog/README.md) select declaration-local ownership and
uniform `{assumption, argument}` objects; parameterless applications omit `argument`.
There are no RC-level parameters, inherited bindings or bare-ID applications.
Arguments express ordinary function application under this model, not a new binding
relation. Specific unresolved applications are explicitly distinguished from completed
Assignments; no implicit default or all-instance application is allowed.

Distinguish specification (required duties), enforcement (type/interface/runtime,
protocol, persistence, architectural and Recovery mechanisms), and verification
(compile-time checks, tests, fault injection, runtime checks, review and formal
verification where appropriate). Uniform specification does not mean uniform
enforcement. Evidence references or finite tests do not establish universal proof.
No runtime RC interpreter or general formal verification engine is required.

## Relationships and composition

Relationships need not form a tree. Assumption Assignment has explicit semantics;
binding uses ordinary instantiation/application. No Contract Graph, binding graph
or relationship registry follows. General Obligation/Contract Composition remains
open; parameterization adds no composition axioms.

## Remaining open questions

This revision resolves model-level applicability granularity and parameter binding.
The nine Assumption declaration domains and predicates are selected; specific
application scopes and workflow predicates remain under review. YAML representation
is selected in E-I–E-III; non-conjunctive Assignment, Composition, detailed
Correctness/Fault/Evidence Models, complete finite/infinite History semantics,
incomplete-observation liveness and Recovery architecture remain open. Existing
[Catalog review questions](catalog-review.md)
remain concrete design work. Illustrations do not establish new RCs.
