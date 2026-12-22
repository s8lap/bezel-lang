# 0124 — The string→enum name surface: `E.FromNameOrNull` and `E.NameOf`, compiler-provided per enum

| | |
|---|---|
| **Status** | graduated-v0.293 — superseded — graduated v0.293 (owner-directed 2026-09-04; the owner directed that #2244's surface be designed, fixed and landed, recorded in the 0121/0122 shape; adversarially critiqued 2026-09-05, every finding resolved before landing, the matching table decided for the declared identifier at that round). Landed at v0.293 as §5 of this file: spec §5.4/§8.5/§9.8/§10.4/§17.9, stdlib §2.13/§9.9, rationale §9.12, the code-generation reference (§3.3, §5.1, §5.11, pin → v0.293), three `DECLINED.md` rows, four corpus cases hand-updated (#1380); the compiler catch-up is [#3862](https://github.com/s8lap/bezel-lang/issues/3862). (prior: `accepted — owner-directed 2026-09-04`, authored against v0.291.) |
| **Tracking issue** | [#2244](https://github.com/s8lap/bezel-lang/issues/2244) (open since 2026-07-28; the owner's 2026-07-29 ruling: "This issue stays open until the dedicated proposal exists" — this file is that proposal, and the issue closes at the v0.293 landing with the citation). The compiler catch-up issue is [#3862](https://github.com/s8lap/bezel-lang/issues/3862) (§6 is its text). |
| **Target module(s)** | spec — [§10.4](../Bezel_Language_Spec.md#sec-methods-properties-static-members) (the compiler-provided tier: one member becomes three; the example's hand-written `Parse` delegates), [§5.4](../Bezel_Language_Spec.md#sec-enum-casts) (one word), [§8.5](../Bezel_Language_Spec.md#sec-tostring) (one clause), [§9.8](../Bezel_Language_Spec.md#sec-serialization-synthesis) (one sentence — the serialized-name table is named as serialization-only, distinct from the identifier table), [§17.9](../Bezel_Language_Spec.md#sec-the-nameof-operator) (one sentence — `nameof` and `NameOf` read one table); stdlib — [§9.9](../Bezel_Standard_Library.md#sec-enum-compiler-provided-members) (heading and body), [§2.13](../Bezel_Standard_Library.md#sec-the-type-class) (the "building blocks" sentence); rationale — [§9.12](../Bezel_Design_Rationale.md#sec-checked-enum-conversions) (one decision paragraph); code-generation reference — §3.3, §5.1, §5.11 and the pin (process §9's same-commit obligation); `DECLINED.md` — three rows (§4); corpus — four cases hand-updated (§7). No grammar contact; no §28/§30.5 contact. |
| **Written against** | v0.291, HEAD `dc0b60d`, 2026-09-05. Every `file:line` was re-located with `sed -n` on that tree; compiler citations are reads of `src/` (no build exists in the authoring environment — the one claim a build would settle, §6 item 5, is a probe). |
| **Currency** | Quoted: spec §5.4, §8.5, §9.8 (synthesis-eligibility; field-name customization), §10.2, §10.4, §14.2, §17.9, §17.11, Appendix A.3 (`EnumConstant`); stdlib §1 (the Try table, the `*OrNull` tier, the failure-signal rule, the no-dual rule), §2.13, §9.9; rationale §5.18, §9.12, §18; changelog v0.242. Cited without quotation: spec §1, §11.8, §19.6, §27.6; stdlib §9.1, §9.6. Re-verify before graduation: §10.4's example block (the corpus case `spec_0032` transcribes it), §9.9's heading (the manifest's provenance string names it), the code-generation reference's §5.1 tier sentence, and the six v0.292-dependent `old`s (§8). |
| **Origin** | [#2244](https://github.com/s8lap/bezel-lang/issues/2244) (2026-07-28, the stdlib API design review at v0.228) → gap-map row 32 (`stdlib-gap-review-2026-07.md:56`, owner-accepted 2026-07-29: "own small proposal when picked up … name-table lookup, not reflection; the §18 boundary to be stated") → the 2026-09-04 scoping brief (round 2, §2), whose headline recommendation — extend §10.4's compiler-provided tier with a name-keyed sibling rather than mint a generic `Enum.Parse<E>` — this proposal adopts, adds the inverse to, and prices. |

Reference convention: unprefixed `§`-references are spec references at v0.291; stdlib, rationale, changelog and process references are marked. `:NNNN` alone is a line in `docs/Bezel_Language_Spec.md`; other files are named. Every quotation is verbatim from the v0.291 tree. ▲ marks proposed normative text, landed nowhere.

## 0. The surface, in one block

Every enum `E` with underlying type `U` carries, compiler-provided and unoverridable — by a member or by a declared constant — beside the existing member:

```bezel
public static method FromUnderlyingOrNull(value: U): E?;   // shipped v0.242 (#3044)
public static method FromNameOrNull(name: string): E?;     // ▲ v0.293 — band 2, total
public static method NameOf(value: E): string;             // ▲ v0.293 — total
```

`FromNameOrNull` and `NameOf` are the two directions of one table — the enum's declared-identifier table: each constant's own bare identifier, the table §17.9's `nameof(E.A)` reads at compile time and stdlib §2.13's `Type.EnumNames` lists. `E.NameOf(E.A) = nameof(E.A)` for every written constant; `NameOf` extends that to a runtime value. Matching is exact: ordinal, case-sensitive, nothing trimmed; a digit string names no constant because no identifier begins with a digit. Under duplicate values, `NameOf` gives the first-declared constant's identifier and `FromNameOrNull` accepts every declared identifier, so the pair round-trips up to aliasing. A `serialized "<name>"` rename (§9.8) changes the encoded form only and is invisible to both. No throwing tier, no `Try` shape, no generic `Enum.Parse<E>`, no change to `ToString` (§4 records each decline, and the serialized-name alternative with it).

## 1. The gap

**As filed.** #2244: "There is no `Enum` static class and no generic string→enum parse anywhere in the stdlib. §2.13's `Type.EnumNames`/`EnumValues` are described as 'the building blocks for … string-to-enum parsing' but no parse member exists … The common workload is config/CLI strings → enum (log levels, modes, formats). Today the only spelling is a hand-written per-enum `case` — idiomatic for one enum, boilerplate at N enums." The sketch — `Enum.Parse<E>`/`TryParse<E>`/`ParseOrNull<E>` "where `E: enum`", "matching declared constant names (ordinal, case-sensitive; no numeric strings — those are the §5.4 cast's job)" — was explicitly "needs design, not proposed here". Both facts still hold at v0.291: `grep -rn 'Enum\.Parse\|FromName' docs/ src/ tests/` finds nothing, and stdlib §2.13 still says it (`docs/Bezel_Standard_Library.md:634`).

**The spec's own example is the boilerplate.** §10.4's `Priority` (`:1718-1736`) hand-writes both directions: a `Name` property over a `case` (value → name) and a `public static method Parse(text: string): Priority?` over a `case` (name → value). Rationale §9.12 already found the first was costing the documents (`docs/Bezel_Design_Rationale.md:1228`).

**One premise of the issue is wrong and the gap is wider than filed.** The issue says "the constant-name table already exists for `ToString` and serialization synthesis". It exists for serialization only: §8.5 (`:1238`) renders an enum by "the type's qualified name" — `$"{Priority.High}"` is `"App.Priority"`, not `"High"`. So there is no value→name surface for a runtime value either, outside a serializer. §17.9's `nameof` (`:3479-3500`) is the closest existing surface and falls short on the one axis that matters: it takes a written constant, not a value — `nameof(Priority.High)` is `"High"`, but for `v: Priority`, `nameof(v)` is `"v"`, the local's name ("the source-level name of an identifier as a compile-time `string` constant"; "for a dotted expression, the result is the rightmost identifier"). It is, however, the table the value→name direction must agree with (§3.2). A parse without an inverse over a runtime value is half a round trip; §3.4 takes the inverse.

## 2. The existing surface (what this proposal builds on — every item verified)

| Precedent | Where | What it gives 0124 |
|---|---|---|
| The compiler-provided per-enum static, `FromUnderlyingOrNull(value: U): E?` | spec `:1754-1768`; stdlib `:5309-5318`; rationale `:1230`; changelog v0.242 | The device: "no declaration is written, and no user declaration may override or overload it (it joins the type's surface the way §11.8's compiler-provided conformances join the primitives)". Shipped and implemented (#3044): the user-declaration reject at `src/sema/TypeResolution_Checks.cpp:670-684` (over `t->members` before any `dynamic_cast`, so a constant of that name is already rejected — §3.9), call typing at `src/sema/ExprTypecheck_Calls.cpp:1910-1960`, the no-`MethodSymbol` exemption at `:19736-19753`, `enumTypeNamedBy` at `src/sema/ExprTypecheck_impl.hpp:824-830`, lowering at `src/codegen/LlvmBackend_Exprs2.cpp:8784-8840` via `enumDeclaredValueTest` (declared `src/codegen/LlvmBackend_impl.hpp:15235-15236`, comment `:15228-15234`; `tryLowerEnumFromUnderlyingOrNull` declared `:15239-15242`), dispatched from `src/codegen/LlvmBackend_Calls2.cpp:4251-4255`. 23 `src/` hits, 48 `tests/` hits across 7 test files. |
| `nameof` | spec §17.9 `:3479-3500`: "`nameof(expr)` returns the source-level name of an identifier as a compile-time `string` constant … For a dotted expression, the result is the rightmost identifier … `nameof(BankAccount.Deposit) // "Deposit"`" | The identifier table, already normative and already read by a compile-time operator; `E.NameOf(E.A)` must equal `nameof(E.A)` (§3.2). |
| `Type.EnumNames`/`EnumValues` | spec `:3535-3536`; stdlib `:618-620` ("member names, declaration order"), `:634` ("each member's source name"); §2.13 is spec-ahead-of-impl (`:586`, #3819) | The same identifier table, listed; declaration metadata that now agrees with the parse surface by construction (§3.6). |
| The serialized-name table | spec §9.8 `:1526`, `:1611` ("each enum member's declared name as its serialized value"), `:1613` ("On an enum constant, the constant is encoded as `<name>` rather than its identifier"), A.3 `:10699-10704`; `src/sema/EnumValues.hpp:107-114` (`enumConstantWireName`), `:127` (`enumConstantWireNames`); `Emitter::emitEnumSerialize` (`src/codegen/LlvmBackend_Serialization.cpp:802-825`), `emitEnumDeserialize` (`:1755`) | The table the parse surface does not read — serialization-only, by the coordinator's decision (§3.2); its first-match-in-declaration-order chain is nonetheless the codegen shape `NameOf`/`FromNameOrNull` reuse over the identifier list (§6). |
| Duplicate constant values | spec §10.2 `:1700`: "serialization synthesis writes the first-declared constant's name for a shared value and accepts every declared name on read" | The aliasing rule both new members adopt (§3.5). |
| The checked cast and its tiering | spec §5.4 `:791-795`: "There is no value of an enum type that is not equal to a declared constant" | `NameOf` is total (§3.4 records the derivation); the two-tier pattern is the model. |
| stdlib §1's tiering | `:46` (the `*OrNull` tier), `:59` (band 2), `:68` (the no-dual rule), the Try table `:40-46` | The classification (§3.3). |
| §14.2's constraint table | `:2417-2432` — no `enum` | Why the generic shape is unspellable (§3.8). |
| The reflection boundary | rationale §5.18 `:722-731`, §18 `:2272` | The §18 boundary statement (§3.7). |
| Existing decisions nearby | `DECLINED.md:234` (`FromUnderlyingUnchecked`, `deferred`), `:264` (flags niceties, `deferred`), `:310` (enum-constant target-typing, `deferred`), `:91` (leading-dot lookup, `rejected`); rationale §9.12 *The flags question, investigated* (`:1232`: "no flags idiom exists … the checked rule is total, with no unchecked side door") | None is contradicted (§3.9). |

## 3. Design

### 3.1 The two members

```bezel
public static method FromNameOrNull(name: string): E?;   // ▲
public static method NameOf(value: E): string;           // ▲
```

Compiler-provided on every enum `E`, at every nesting depth (#3601's walker already reaches nested enums for `FromUnderlyingOrNull`); no declaration is written; a user member or declared constant named `FromNameOrNull` or `NameOf` on an enum is a compile error, exactly as for `FromUnderlyingOrNull` (`src/sema/TypeResolution_Checks.cpp:676-684` already rejects a constant of that name, since constants sit in `t->members` — §3.9 records the spec text catching up). Both are total. Both are statics with the enum type as receiver — the shape sema's recognition device (`enumTypeNamedBy`) already handles.

### 3.2 The matching rule: the declared-identifier table, exactly

**Which name.** `FromNameOrNull` matches against — and `NameOf` returns — the constant's declared identifier: the bare name as written, never a qualified `E.A` spelling. Not the serialized name, and not both. This is the table §17.9's `nameof` reads and stdlib §2.13's `EnumNames` lists, so after 0124 three surfaces agree on every enum, renamed or not: `Mode.NameOf(Mode.Fast) = nameof(Mode.Fast) = typeof(Mode).EnumNames[i] = "Fast"`. Reasons, in order of weight:

1. Coherence. `nameof` and `NameOf` are one letter apart and both mean "the name of this constant"; if they read different tables they disagree on every renamed enum — a defect generator with no diagnostic. `EnumNames` is documented as the building block for validation lists and help text; a list that validates against a different table than the parser reads accepts what cannot be parsed and rejects what can. One table closes both.
2. The serialized name is a statement about the encoded form. §9.8's rename clause is scoped by its own words — "the constant is encoded as `<name>` rather than its identifier" — and the encoded form already has its own complete round trip (§9.8's synthesized `Serialize`/`Deserialize`). A program that receives a wire spelling parses it as what it is: serialized text, through the §2.15 deserializers.
3. Well-definedness by construction. Identifiers are unique within a declaration (a duplicate constant name is a redeclaration), so `FromNameOrNull`'s answer is unique without leaning on §9.8's uniqueness clause — whose reach over enum constants (it speaks of "the type's components") is a reading question this proposal no longer needs to settle (§3.9).
4. The cost, and why it is accepted. A configuration or CLI boundary that wants to accept the wire spelling of a renamed constant cannot use `FromNameOrNull` for it; the remedy is serialization — the string is deserialized as the serialized form it is. The declined alternative (serialized-name matching) would instead couple the two boundaries: adding `serialized "lvl_high"` for a JSON reason would silently re-key every `FromNameOrNull("High")` call to `null`, with no diagnostic. Recorded in `DECLINED.md` with the bar the coordinator set (§4 row 3).

**Comparison.** Exact: ordinal code-point equality (stdlib §9.6's `=`), case-sensitive, no trimming, no normalization. `"high"` does not match `High`; `" High"` does not match `High`. A caller that wants case-insensitive acceptance normalizes first — a policy the boundary owns; an enum cannot know which policy a boundary wants. The issue's own sketch asked for exactly this.

**Digit strings.** `"2"` names no constant — an identifier never begins with a digit (§1) — so the issue's "no numeric strings" holds by construction. The underlying-value direction is `FromUnderlyingOrNull`; a boundary that accepts both spellings composes the two in real syntax — `var v := E.FromNameOrNull(s); if v = null then var n := int.ParseOrNull(s); if n <> null then v := E.FromUnderlyingOrNull(n!); end; end;` for an `int`-backed `E` (`int.ParseOrNull`: stdlib §9.1, `:4963`). Keeping the axes separate is the reasoning §10.4 gives for `FromUnderlyingOrNull`'s parameter being `U` exactly.

**Empty string, `string?`.** `""` is `null` (no identifier is empty). The parameter is non-nullable `string`; a `string?` in hand is narrowed first (`s!` or a null test) — ordinary §5.1 assignability, stated in stdlib §9.9 for boundary code's benefit.

**Duplicate values (§10.2).** `NameOf` returns the first-declared constant's identifier for a shared value; `FromNameOrNull` accepts every declared identifier. §3.5 states what round-trips and what does not.

### 3.3 Tiering under stdlib §1

- Band 2, and only band 2. An unrecognized name at a config/CLI boundary is "the absence of a queried value — a lookup … whose target may legitimately not be there — expected, and carrying no information beyond its occurrence" (stdlib `:59`); the value shape is the nullable return, and an enum payload is a non-nullable value type, so `E?` carries the whole signal (stdlib §9.9 already makes this argument, `:5318`).
- No throwing tier (`FromName`) — and no assert tier on the name axis at all. The no-dual rule *permits* an assert-shaped twin (stdlib `:68`) and does not require one. `FromUnderlyingOrNull`'s assert tier is the checked cast, which pre-existed; the name axis has no cast, and 0124 adds none: `E.FromNameOrNull(s) ?? throw new …` is the recorded idiom for the assert stance (§10.4's own example block teaches it), not a tier. The `OrNull` suffix is kept without a non-`OrNull` sibling for uniformity with `FromUnderlyingOrNull` and because band 2's naming convention is the suffix, not the pair. Why no compiler-provided thrower: it would have to choose one exception type for every program where the call site knows which is right (`ProtocolException`, `ConfigException`, `ArgumentException("…", "text")`), and a user who wants a named throwing tier on one enum declares it in three lines — the rewritten §10.4 example shows exactly that (`Parse` delegating to `FromNameOrNull`). Recorded with a reopening bar (§4 row 2).
- No `Try` shape. Shape (c)'s false path assigns `default(T)`, but an enum has no `default(E)` unless a zero-valued constant is declared (§17.11; §3.6's defaultable row at `:534`: "an enum declaring a zero-valued constant"), so shape (c) has no honest false-path value for the general enum; shape (b) is "reserved for acquisition-shaped members" (stdlib `:46`).

### 3.4 The mirror: `NameOf`

**Why it is needed.** Without it the value→name direction for a runtime value exists only inside a serializer: §8.5 renders the type name, `nameof` needs a written constant, `EnumNames` is spec-ahead-of-impl reflection indexed by position, and the §10.4 example hand-writes a `case`. Log lines, CLI output, error messages ("unknown mode; valid modes: …"), and any program that emits the strings it later parses need it.

**Coherence with `nameof`.** For every written constant `E.NameOf(E.A) = nameof(E.A)`; `NameOf` is the runtime extension of a compile-time operator over the same table, and §10.4 and §17.9 each say so in one sentence. The name `NameOf` is kept because of that identity — the two spellings differ in case exactly as a compile-time operator (lower-case keyword) and a member (PascalCase) differ everywhere else in the language, and they never disagree on a value.

**Why a static `NameOf(value: E)` and not an instance `Name` property.** (i) `Name` is the name §10.4's own example — and by extension real code — gives to a user-declared property on enums; a compiler-provided member of that name would break the spec's example and every enum that declares its own `Name`. (ii) The compiler-provided tier is static by construction — sema recognizes it by a type-naming receiver (`enumTypeNamedBy`), and codegen dispatches before ordinary member lookup because no `MethodSymbol` exists; an instance member would be the first compiler-provided instance member on an enum, with a new recognition path through value receivers and boxed dispatch to settle. (iii) `E.NameOf(v)` reads as the inverse of `E.FromNameOrNull(s)`. A user who wants the instance spelling writes `public property Name: string => Priority.NameOf(this);`.

**Totality, derived once.** `NameOf` never lacks an answer because no producer of an undeclared enum value exists: §5.4 `:795` states it outright; §17.11's rider makes `default(E)` on a zero-less enum an error (`:534`); §9.8's `Deserialize` rejects an unmatched name; the unchecked entry point is `deferred`, not shipped (`DECLINED.md:234`); §32.13's C-compatible field set admits scalars, inline arrays and records, not enums; and rationale §9.12 establishes no flags idiom exists, so a combined value is not an `E` value at all.

**Why not change `ToString`'s default.** §8.5's qualified-name default for enums is a separate rule with a blast radius the size of every interpolated enum in every program, has its own record, and is adjacent to a recorded deferral (`DECLINED.md:264`). Leaving it, and stating the one-line opt-in — `public override method ToString(): string => Priority.NameOf(this);` — keeps 0124 to its question (§4 row 3).

**The price of the alternative (parse only).** Every emitting program keeps its hand-written table; the spec's example keeps its `Name` boilerplate beside a compiler-provided parse; the round-trip laws cannot be stated; and a later `NameOf` is a second revision touching the same sites. The cost of taking it now: one more reserved name on every enum (`NameOf` — no enum in `src/`, `tests/`, `docs/` or the corpus declares a member or constant of that name; the `docs/` hits are Appendix A.7's `NameOfExpr` production, the `src/` hits C++ identifiers), one more arm at each compiler site (§6).

### 3.5 Round-trip laws (normative, stated in §10.4 — up to aliasing)

For every enum `E`: (1) `E.FromNameOrNull(E.NameOf(v)) = v` for every `v: E` — always. (2) `E.NameOf(E.FromNameOrNull(s)!) = s` for every `s` that is the first-declared identifier of its value; where constants alias (`Legacy := 1, Current := 1`, §10.2's example), every declared identifier reads back to the one value and `NameOf` writes the first-declared one, so `E.NameOf(E.FromNameOrNull("Current")!) = "Legacy"`. Law (1) needs only that identifiers are unique within a declaration, which they are by construction.

### 3.6 The three tables are one

`nameof(E.A)` (§17.9, compile time), `typeof(E).EnumNames` (stdlib §2.13, listing), and `E.NameOf`/`E.FromNameOrNull` (§10.4, runtime) read the declared-identifier table; a help text or validation list built from `EnumNames` matches the parse surface exactly, always. The serialized-name table (§9.8) is the encoded form and nothing else. There is no one-call spelling that lists the serialized names outside a serializer; none is needed, since that table is consumed only by §9.8's own synthesized code. 0124 does not change `EnumNames` (unimplemented, #3819); it retires §2.13's claim that the pair is the building block for parsing and formatting (those are now the enum's own members) while keeping its listing role (Part B, L1).

### 3.7 The §18 boundary (the owner's ruling requires it stated)

`FromNameOrNull` and `NameOf` are not reflection in the sense rationale §18 declines. The table consulted is a compile-time constant of one declaration — the same identifier list `nameof` folds at compile time; the string names a constant of a statically known type, never a member of an arbitrary type; nothing enumerates members, reaches a member by name, reads an attribute, or constructs. Rationale §5.18 draws its line "at lattice metadata because that costs nothing" and classifies enum introspection as "closed, stateless, ownership-free — the safest introspection that exists"; the two members are strictly inside that line — they expose less than `EnumNames` does. Rationale §18's reflection item is unchanged; no shipped marker is owed there.

### 3.8 Why per-enum static, not `Enum.Parse<E>` — and what that gives up

The gap-map row's shape needs `where E: enum`. §14.2 has no such constraint; `where E: value` admits "records, enums, choices, primitives, inline arrays … the unit type", so `Enum.Parse<E>` is either unspellable or under-constrained, and a new constraint kind is a §14.2 design change with Appendix A, §3.6 and constraint-satisfaction knock-on — bought for one member family. A `System.Enum` static class would be a new stdlib type made only of compiler intrinsics. The per-enum static needs neither: the device exists, is enforced, and is implemented.

**What the per-enum device gives up: reach from generic code.** A compiler-provided static is recognized by an enum type name (`enumTypeNamedBy`), so from a type parameter there is no route to it — a generic config binder `public method Bind<T>(text: string): T? where T: value => T.FromNameOrNull(text);` has no spelling under 0124 at any constraint. That is the one thing the generic shape uniquely buys, and it is accepted because no filed workload asks for it; it is also the precise reopening trigger (§4 row 1).

### 3.9 Adjacencies kept, not amended — and one spec catch-up carried

- Reserved names reach constants (spec catches up to the compiler). `checkEnumRestrictions` tests `m->name == "FromUnderlyingOrNull"` over `t->members` before any `dynamic_cast` (`src/sema/TypeResolution_Checks.cpp:676`), and constants are in `members` (`sema::enumConstantWireNames` iterates and casts to `EnumConstantSymbol`, `src/sema/EnumValues.hpp:127-132`) — so a constant named `FromUnderlyingOrNull` is already rejected while §10.4 speaks only of "no user declaration". §10.4's new text says "a member or a declared constant" for all three names; the delta closes in this revision and needs no separate issue.
- §9.8's uniqueness clause and enum constants. `:1613` scopes the collision error to "the serialized names of the type's components", while `:1611` distinguishes components from enum members; whether the clause reaches enum constants is a reading question, and this read located no sema diagnostic for it (154 `serialized` mentions in `src/sema/*.cpp`, none a collision diagnostic; the two `tests/` files pairing `serialized` with `duplicate` are record-constructor tests). 0124 no longer depends on it (identifiers are unique by construction). It is filed as its own spec question, [#3863](https://github.com/s8lap/bezel-lang/issues/3863) — not asserted either way (process §5 item 3b).
- Method-reference form (§27.6). The compiler treats `E.FromUnderlyingOrNull` as callable only (`src/sema/ExprTypecheck_Calls.cpp:19745-19749`: "a §27.6 method-reference form for it is unspecified"). The two new members inherit that posture; one question for all three, left where it is.
- Unqualified use inside the enum's own body. The normative text and every example spell the receiver (`Priority.FromNameOrNull(text)`), matching the implemented recognition device; the bare form is the same open question as for `FromUnderlyingOrNull`.
- Flags. No flags idiom exists (rationale §9.12 *The flags question, investigated*, `:1232`); a combined value is not an `E` value, so `NameOf` has nothing undefined to answer. `DECLINED.md:264`'s deferred niceties are untouched.
- `ToString` (§8.5), `EnumNames` (§2.13), the unchecked entry point (`DECLINED.md:234`) — untouched.

## 4. Alternatives declined (each a `DECLINED.md` row, class `declined-at-proposal`)

| # | Alternative | Why declined | Reopening bar |
|---|---|---|---|
| 1 | A generic `Enum.Parse<E>`/`TryParse<E>`/`ParseOrNull<E>` family, a `System.Enum` static class, and the `where E: enum` constraint they need | §3.8: unspellable without a new §14.2 constraint kind or under-constrained under `where E: value`; a stdlib type made only of intrinsics; the per-enum device is shipped, enforced and implemented. What is given up and accepted: reach from generic code — a generic `Bind<T>(s): T?` has no spelling. | Generic user code — or a second compiler-known member family — that needs the enum domain as a generic constraint (a real program, §2.8.5's bar); then `where E: enum` is the question on its own merits, and `Enum.Parse` follows from it rather than preceding it. |
| 2 | A throwing `E.FromName(name): E` tier, and a shape-(c) `E.TryFromName(name, out result: E): bool` | §3.3: the precedent shipped without a throwing twin; the name axis has no assert tier and `?? throw` is the recorded idiom; a compiler-provided thrower must pick one exception for every program; shape (c) has no honest `default(E)` on an enum without a zero constant (§17.11). | Measured `?? throw new …` boilerplate at scale in real programs, or a stdlib consumer that needs one shared exception type for name failures. Shape (c) stays blocked on `default(E)` regardless. |
| 3 | Matching the serialized-name table (`serialized "<name>"` renames, alone or beside the identifier); a compiler-provided instance `Name` property; and changing §8.5's enum `ToString` default to the constant's name | §3.2: coherence — `nameof`, `EnumNames` and `NameOf` must read one table, and the serialized name is by §9.8's own words the encoded form, which already round-trips through the serializers; serialized-name matching would let a JSON-motivated rename silently re-key a CLI/config parse. §3.4: `Name` collides with §10.4's own example and would be the first compiler-provided instance member on enums; `ToString`'s default is a separate rule with its own blast radius. | For the serialized table: a CLI/config parsing need that wants the wire spelling — the remedy is then serialization (the §2.15 deserializers over that text), not this surface; reopen only on evidence that that remedy is unusable in practice. For `ToString`: a real program showing the qualified-name default is a defect, filed against §8.5 as its own design change. The instance `Name` is closed on the collision and the static-receiver device. |

## 5. The normative text (▲ throughout; the exact `old → new` edits are Part B)

### 5.1 Spec §10.4 — the tier paragraph and its example (replaces `:1754-1768`; full text at Part B S6)

The tier sentence becomes "three compiler-provided static members — no declaration is written, and no user declaration — a member or a declared constant — may override or overload any of them"; the signature block lists three; the `FromUnderlyingOrNull` paragraph and example are unchanged; then the name pair paragraph (identifier table; `nameof` identity; exact comparison; digit strings; totality; aliasing and the two laws up to aliasing; `serialized` is encoded-form-only; §5.18; the `ToString` opt-in on `Priority`) and a five-line usage fence.

### 5.2 Spec §10.4 — the example's `Parse` (replaces `:1729-1735`)

```bezel
  public static method Parse(text: string): Priority =>
      Priority.FromNameOrNull(text)
      ?? throw new ArgumentException($"unknown priority {text}", "text");
```

(`ArgumentException(message, paramName)` is a `pure constructor`, spec `:9348`.) The `Name` property stays — its paragraph teaches exhaustiveness — and gains one sentence saying so (Part B S5).

### 5.3 Spec §9.8, §17.9, §8.5, §5.4 — one sentence, one sentence, one clause, one word (Part B S3, S7, S2, S1)

### 5.4 Stdlib §9.9 (heading, lead, signatures, the name-pair paragraph), §2.13 (one sentence) (Part B L1–L5)

### 5.5 Rationale §9.12 — the decision record (Part B R2)

### 5.6 Code-generation reference — pin, §3.3, §5.1, §5.11 (Part B C1–C3)

## 6. Compiler obligations (the catch-up issue's body — exact sites)

The spec at v0.293 requires; the compiler at `dc0b60d` provides only `FromUnderlyingOrNull`. One arm beside each existing arm:

1. User-declaration reject — `src/sema/TypeResolution_Checks.cpp:676-684` (`checkEnumRestrictions`, inside `forEachTypeAndNested`, #3601): reject a member or constant named `FromNameOrNull` or `NameOf` with the same diagnostic shape, at every nesting depth (the constant case already works for `FromUnderlyingOrNull` because the check precedes the `dynamic_cast`s — keep it that way).
2. Call typing — `src/sema/ExprTypecheck_Calls.cpp:1926-1960` (the `fma->member == "FromUnderlyingOrNull"` arm, keyed on `enumTypeNamedBy`): `FromNameOrNull` — exactly one argument, parameter name `name`, argument assignable to `string` (so `string?` is rejected until narrowed), result `E?`; `NameOf` — exactly one argument, parameter name `value`, argument assignable to `E`, result `string`. Stamp the result type on the error path too.
3. No-`MethodSymbol` exemption — `src/sema/ExprTypecheck_Calls.cpp:19749-19753`: extend the `calleeOfCallCtx_` gate to the two names (callable position only — the §27.6 posture is inherited).
4. Lowering — `src/codegen/LlvmBackend_Calls2.cpp:4255` dispatch, and two siblings of `Emitter::tryLowerEnumFromUnderlyingOrNull` (`src/codegen/LlvmBackend_Exprs2.cpp:8784`, declared `LlvmBackend_impl.hpp:15239-15242`) over the enum's constants in declaration order by identifier (`EnumConstantSymbol::name`, not `enumConstantWireName` — the serialized name must not leak into this surface): `FromNameOrNull` — a first-match chain of string equality (the helper the `case`-over-string lowering uses) producing the nullable-enum struct (`nullableValueStructTy`), null on no match; `NameOf` — the shape of `emitEnumSerialize`'s first-match chain over the underlying value (`src/codegen/LlvmBackend_Serialization.cpp:802-825`, compare at `enumLlvmType` width, #740) yielding the identifier as a string constant. Both total: no throw path. Imported enums: identifiers cross the module boundary as `MetaMember` names already — add an `xmod_` test with a renamed constant to prove the serialized name is not what comes back.
5. Probe, filed separately if it fails (predates 0124): whether sema rejects two enum constants with equal serialized names (`A serialized "x", B serialized "x"`) as §9.8 `:1613` may require — this read located no such diagnostic, and §9.8's clause reach over enum constants is itself filed as a spec question at the landing. Not load-bearing for this surface.
6. Comment refresh (N11): the §9.8 sentence S3 rewrites is quoted in comments in `src/codegen/LlvmBackend_Serialization.cpp`, `tests/module/xmod_enum_serialization_3140_test.cpp`, `tests/module/xmod_record_serialization_3140_test.cpp`, `tests/codegen/serialization_synthesis_550_test.cpp` (`grep -rlF 'writes the member'`); no diagnostic is pinned on it — refresh the citations when these files are next touched.
7. Tests (spec-cited "spec §10.4, v0.293" / "stdlib §9.9, v0.293", `runAot` only): codegen — identifier match; a `serialized`-renamed constant answers to its identifier and returns `null` for the rename; case mismatch, leading/trailing whitespace, digit string, empty string → `null`; duplicate-value enum (`NameOf` first-declared; `FromNameOrNull` both identifiers; law (2) fails on the alias exactly as §10.4 says); law (1) over every constant; `E.NameOf(E.A) = nameof(E.A)` for every constant; `short`/`long`/`ulong`-backed enums; a nested enum; a serialization round trip showing `NameOf(v)` differs from the JSON string when the constant is renamed. lit/sema — user member and user constant of each name rejected (module-level and nested); wrong argument type; `string?` argument rejected; named-argument mismatch; a bare (non-call) reference falls through to the ordinary no-member reject. module — `xmod_` with a renamed imported enum.

## 7. Corpus accounting (#1380 — hand-updated in the landing commit, never regenerated)

| Case | Section | Today | Action |
|---|---|---|---|
| `spec_0032.bzl` | spec §10.4 example | `skip` / `blocked-on-#1723 (stdlib-unresolved: FrozenArray)` | transcribe the new `Parse` (keeps its `FrozenArray` comment lines and class) |
| `spec_0033.bzl` | §10.4 signature block | `skip:signature-listing` | three signatures |
| `spec_0034.bzl` | §10.4 usage block | `skip:incomplete-fragment` | unchanged (carried over verbatim) |
| `stdlib_0150.bzl` | stdlib §9.9 signature block | `skip:signature-listing` | three signatures; the manifest's section string (`99-Enum-types-the-compiler-provided-FromUnderlyingOrNull-v02`) is provenance today, but the next regeneration's `(doc, section, content)` matcher will treat the case as unmatched and re-classify it — expected, noted here so it is not read as drift |
| `codegen_0003.bzl` | code-generation reference §3.3 | `skip:literal-listing` | two comment lines added |
| (new) the §10.4 name-pair usage fence | spec §10.4 | — | not added: the corpus is one case short until the next regeneration (`EXTRACT` 511 → 512, exactly `+1`) |

All four hand-updated cases are `skip`/`n/a`; none newly runs a member the compiler lacks, so the gate's conformance phase cannot turn red. Deletion-shaped obligations (process §6): none.

## 8. Change class, gate, composition, sequencing

Design change (process §2) → this proposal (§6) → ruling-class graduation at v0.293. Kernel: no contact. Body-locality: local. Composition with v0.292 (§14.5, §16, §27.3, §28.14; stdlib :4193): no shared section; the shared lines are the four version headers, the code-generation pin, and the changelog tail — six v0.292-dependent `old`s (the four headers, the pin, and the entry's `(v0.292 → v0.293)` parenthetical) — taken after v0.292 by construction. Two commits: the proposal file as `accepted` with its Live-queue row, then the revision with the status flip and the row moved.

## 9. Questions — answered

Q1 — identifier (taken; coordinator's decision at the critique round, on coherence with `nameof` and `EnumNames`) vs serialized name (declined, §4 row 3). Q2 — ship `NameOf` with `FromNameOrNull` (taken) vs parse only (priced, §3.4).
