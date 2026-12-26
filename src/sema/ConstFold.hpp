#pragma once

// §15.1 / §22.12: compile-time integer constant folding shared by the passes
// that need to evaluate an integer-valued constant expression — inline-array
// sizes (`[N]T`, type resolution) being the first consumer. Kept as a free
// function taking an identifier-resolution callback so each caller supplies its
// own name lookup (member consts on the enclosing type, locals in the lexical
// scope, …) while the structural arithmetic logic lives in exactly one place.

#include <functional>
#include <optional>

#include "ast/Node.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// fix #11348 / #11349 (§6.3 / §6.5 / §17.14, v0.376): the primitive type of
// a REFERENCE to a named constant — a bare identifier (`Z`) or a qualified
// one (`K.Z`, `Lib.K.Z`). The callback answers nullopt when the reference is
// not a constant, when its type is not a primitive value type, or when the
// name does not resolve at all.
//
// It is the ONE channel by which the AST-only folder learns the TYPE of a
// constant it cannot type structurally: a `uint` const's complement is the
// `uint` complement (§6.5), and a `double` const's divisor has no
// division fault (§6.3).
using ConstRefTypeResolver =
    std::function<std::optional<PrimitiveType>(const ast::Expr&)>;

// fix #11445 (§17.14 / §20, v0.377): the `if` expression's CONDITION
// decision — §20's question ("Conditions are evaluated in textual order; the
// first `true` condition selects its branch, the `else` branch is selected
// when none holds, and only the selected branch is evaluated") asked of ONE
// folder.
//
// The TYPED folder answers it: `ExprTC::foldBoolConstTC` decides a boolean
// literal, a `not`, an `and`/`or`, a comparison over constants of any type
// (through `ExprTC::foldComparisonTC` — integers, `char`, `string`, `bool`,
// an enum member, a local or class `const`, an imported `const`), a `bool`
// `const` reference, and a nested `if`. The shared folder ASKS: it takes the
// decider as a callback and never decides the condition itself, so there is no
// second, narrower folder that can disagree with the typed one about which
// branch an `if` expression selects — a disagreement that would make the
// shared fault probe report a fault in a branch the compile-time evaluation
// never evaluates.
//
// `depth` is the caller's fold depth, so the decider keeps the typed folder's
// own depth guard in force.
//
// A caller with no typed folder — the type-resolution sites, which run BEFORE
// the expression pass — passes none. The shared folder then keeps the
// historical behaviour: no branch is selected, so no branch's fault is charged
// to the expression, and the expression has no value.
using ConstIfDecider =
    std::function<std::optional<bool>(const ast::Expr&, int depth)>;

// fix #11348 / #11349 (§4.2 / §4.3 / §4.4 / §6.2, v0.376): the primitive
// type of a constant expression, decided from its AST shape:
//   * an integer literal — `int`, or the type its suffix names (`long`,
//     `uint`, `ulong`); an unsuffixed literal beyond `int`'s range is a
//     TARGET-TYPED integer constant (§4.2) whose type the context decides,
//     so its type is not decidable here;
//   * a floating-point literal — `double`, `float` (an `f` suffix) or
//     `decimal` (an `m` suffix);
//   * a character, boolean or string literal — `char`, `bool`, `string`;
//   * a unary `-`/`+`/`~` — its operand's type; a unary `not` — `bool`;
//   * a binary arithmetic or bitwise operator — the §6.2 promotion of its
//     two operand types; a comparison — `bool`;
//   * an `(if …)` — its branches' type;
//   * a reference to a named constant — the type `typeOfRef` answers.
//
// nullopt when the shape does not decide the type (an unknown reference, a
// `null` literal, a mixed `double`/`decimal` operation, a target-typed
// integer literal). A nullopt answer is never a guess: every caller treats
// it as "the type is not known" and keeps its historical behaviour.
std::optional<PrimitiveType> constantExprType(
    const ast::Expr& e,
    const ConstRefTypeResolver& typeOfRef,
    int depth = 0);

// Fold `e` to a compile-time `long long`. Admits integer literals, unary
// `+ - ~`, binary arithmetic/bitwise (`+ - * / % << >> & | ^`), and bare
// identifiers — the latter resolved through `resolveIdent(name, depth)`, which
// returns the identifier's integer value or nullopt when the name is not an
// integer-valued compile-time constant. `resolveIdent` should thread `depth`
// back into a nested foldIntConst call when it recurses into a const's
// initializer, so the shared depth guard bounds cyclic const references.
// Returns nullopt for any expression that is not a foldable integer constant.
//
// fix #5402 (§10.2, v0.315): an optional `resolveMemberAccess` callback
// handles qualified enum-constant references (`E.A`) in enum value initializers.
// The callback takes the base expression and member name; if the base refers
// to the current enum and the member is an earlier sibling constant, it
// returns that sibling's underlying value. On error (self/forward reference)
// the callback should return `std::nullopt` and set `*errorSeen = true`.
//
// fix #11349 (§6.5, v0.376): an optional `typeOfRef` callback answers the
// primitive type of a reference to a named constant. It is what lets the
// complement be computed at the OPERAND's width and signedness — `~0u` is
// the `uint` complement (4294967295), not the `int` one (-1) — and what tells
// the division-by-zero probe that a `float`/`double` divisor has no fault
// (§6.3). Nullopt (the default) keeps the historical shape-only behaviour:
// the complement at the `int` width, and every un-foldable divisor treated
// as a possible zero.
//
// fix #11445 (§17.14 / §20, v0.377): an optional `decider` callback answers
// the `if` expression's condition (see `ConstIfDecider`) — the TYPED folder
// decides it, so the value this folder returns and the fault the sibling
// probe reports are the SAME branch. Nullopt (the default) keeps the
// historical behaviour: an `if` expression has no value here, and the fault
// probe does not look into its branches.
std::optional<long long> foldIntConst(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth = 0,
    std::function<std::optional<long long>(
        const ast::Expr& base, std::string_view member, bool& errorSeen)>
        resolveMemberAccess = nullptr,
    const ConstRefTypeResolver* typeOfRef = nullptr,
    const ConstIfDecider* decider = nullptr);

// §17.14 (v0.184, #1688): does the compile-time-constant value `v` fit the
// representable range of integer-family primitive type `p`? Shared by every
// const evaluation-fault check (class-level and local `const` alike) so a
// folded value that overflows its declared/inferred type — `const B :=
// 2147483647 + 1;` folds to 2147483648 in `foldIntConst`'s unchecked 64-bit
// arithmetic, which does not fit `int` — is reported the same way everywhere.
// `p` must be one of the eight integer-family PrimitiveTypes; Long/ULong
// admit any 64-bit pattern (the literal/fold path already bounds them to 64
// bits), so they always fit.
bool fitsConstIntRange(long long v, PrimitiveType p);

// §17.14 (v0.184, #1688): does `e` contain a `/` or `mod` node whose RHS
// folds (via `resolveIdent`) to a compile-time zero? Called when
// `foldIntConst` on the whole expression returns nullopt, to distinguish
// "division/modulo by zero" (a specific evaluation fault, §17.14 — a compile
// error at the constant expression, never deferred to runtime) from "not
// structurally a constant expression" (a different diagnostic, e.g.
// unresolved names). `resolveIdent` should be the SAME resolver passed to
// the sibling `foldIntConst` call so both walks see consistent const values.
//
// fix #11348 (§6.3 / §6.4 / §17.14, v0.376): an optional `typeOfRef` callback
// makes the probe TYPE-AWARE, which is what the rule actually says: §6.3
// gives a binary-float division NO division fault (`1.0 / 0.0` is
// `Infinity`, `0.0 / 0.0` is `NaN`), and §6.4 gives a `decimal` division by
// zero a `DivideByZeroException` — so only an INTEGER or `decimal` divisor
// can be a fault at all. With `typeOfRef`:
//   * a `float`/`double` divisor is NEVER a fault;
//   * a `decimal` divisor is a fault only when its value is zero;
//   * an integer divisor is a fault when its value is zero, and — as before —
//     when its value cannot be folded at all (the conservative reading);
//   * a divisor whose type cannot be decided keeps the conservative
//     reading (reported as a possible division by zero).
// Without `typeOfRef` (the default) the probe is the historical one: every
// un-foldable divisor is reported.
//
// fix #11445 (§17.14 / §20, v0.377): an optional `decider` callback answers
// the `if` expression's condition (see `ConstIfDecider`). §20's Evaluation —
// "only the selected branch is evaluated" — and §17.14's Evaluation — "an
// operand that would not be evaluated at run time is not evaluated at compile
// time and contributes no fault" — make the SELECTED branch the only branch
// whose fault is this expression's fault. The TYPED folder decides the
// condition, so this probe and the value fold agree on the branch. Nullopt
// (the default) keeps the historical behaviour: the probe does not look into
// an `if` expression's branches at all, so no branch's fault is charged to
// the expression.
//
// fix #11497 (§15.1 / §17.14, v0.377): an optional `requireProvenZero`
// narrows the conservative reading to the PROVEN one: the probe then reports
// a division by zero only when the divisor's value FOLDS TO ZERO, and an
// unfoldable divisor is not reported at all. The conservative reading — "we
// cannot prove the divisor non-zero, so we report a possible division by
// zero" — is right for a `const` INITIALIZER (the rule there is about the
// initializer's fold), but wrong for an inline-array SIZE: at the resolver's
// stage a size's operands may name a LOCAL const, which is not bound yet
// (the local const's size is folded by ExprTC, later), so the conservative
// reading would report a division by zero for a size that is perfectly well
// formed.
bool containsConstDivByZero(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth = 0,
    const ConstRefTypeResolver* typeOfRef = nullptr,
    const ConstIfDecider* decider = nullptr,
    bool requireProvenZero = false);

// fix #11461 (§6.1 / §17.14, v0.377): the sibling of `containsConstDivByZero`
// for the ONE integer division whose quotient is not representable —
// `long.MinValue / -1` is 2^63, which no 64-bit type holds. §6.1: "An
// operation whose mathematical result is not representable in the result type
// raises OverflowException" — and at compile time that fault is the compile
// error §17.14 names, reported AT the constant expression. The constant
// folder performs the division in the host's widest signed integer, where
// that one pair is undefined behaviour and traps (the compiler died with a
// SIGFPE, with no diagnostic at all), so the fold DECLINES it and this probe
// finds it.
//
// The `mod` spelling is NOT a fault on that pair: its mathematical result is
// 0, which IS representable — the walk reports the division only.
//
// `resolveIdent` should be the SAME resolver passed to the sibling
// `foldIntConst` call so both walks see consistent const values.
bool containsConstDivOverflow(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth = 0,
    const ConstRefTypeResolver* typeOfRef = nullptr);

// fix #11461 (§6.1 / §17.14, v0.377): the ONE diagnostic text for the
// division-overflow fault, shared by the sites that report it (the
// inline-array size — in the resolver for a member/module const's size, and
// in ExprTC for a local const's size, which the resolver could not fold
// because the local was not bound yet). One spelling of one decision.
std::string constDivOverflowFaultText();

// fix #11497 (§15.1 / §17.14, v0.377): the ONE diagnostic text for the
// division-by-zero fault AT AN INLINE-ARRAY SIZE, shared by the sites that
// report it (the resolver — a member/module const's size, a field's or a
// parameter's size — and ExprTC, for a local const's size, which the
// resolver could not fold because the local was not bound yet). One spelling
// of one decision.
std::string constSizeDivByZeroFaultText();

// fix #11499 (§6.1 / §6.2 / §17.14, v0.377): the sibling probe for the
// ARITHMETIC overflow — a `+`, `-` or `*` whose exact mathematical result
// has no 64-bit representation. §6.1's checked arithmetic: "an operation
// whose mathematical result is not representable in the result type raises
// OverflowException" — and at compile time that fault is the compile error
// §17.14 names, reported AT the constant expression.
//
// The constant folder DECLINES such a node (a faulting expression has no
// value to carry), so the site that folded the expression asks this probe to
// tell the fault from "not a constant" — the same shape as the sibling
// `containsConstDivOverflow`.
//
// `resolveIdent` should be the SAME resolver passed to the sibling
// `foldIntConst` call, so both walks see consistent const values.
bool containsConstArithOverflow(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent,
    int depth = 0,
    const ConstRefTypeResolver* typeOfRef = nullptr,
    const ConstIfDecider* decider = nullptr);

// fix #11499 (§6.1 / §17.14, v0.377): the ONE diagnostic text for the
// arithmetic-overflow fault, shared by the sites that report it (the
// inline-array size — in the resolver for a member/module const's size, and
// in ExprTC for a local const's size). One spelling of one decision.
std::string constArithOverflowFaultText();

// per §6.5 (v0.242, #3045): the shift count's DOMAIN is `0 .. width−1`, where
// width is the bit width of the **left (shifted) operand's type** — 8 for
// `byte`/`sbyte`, 16 for `short`/`ushort`, 32 for `int`/`uint`, 64 for
// `long`/`ulong`. The left operand's SOURCE type is the authority: §6.5 keeps
// the count out of §6.2's promotion ("a narrower left operand is *not* widened
// to match a wider count (`byte << int` yields `byte`, not `int`)"), so
// `byte << k` has domain `0..7` no matter how wide `k` is.
// Returns 0 for a non-integer primitive (`bool`, `char`, the floats,
// `decimal`, `string`, `Object`) — §6.5 rejects those operands on their own
// kind, so there is no domain to check and callers skip.
int shiftCountDomainWidth(PrimitiveType p);

// per §6.5 / §17.14 (v0.242, #3045): a constant shift count outside the §6.5
// domain is an evaluation FAULT — "a compile error at the constant
// expression", exactly like a constant `5 / 0` — so `foldIntConst` declines to
// fold such a node (it has no value). This is the companion probe, the sibling
// of `containsConstDivByZero`: called when `foldIntConst` returns nullopt, it
// finds the offending shift so the caller can report the specific cause
// instead of silently treating the expression as "not constant".
// `resolveIdent` should be the SAME resolver passed to the sibling
// `foldIntConst` call so both walks see consistent const values.
struct ConstShiftDomainFault {
    bool found = false;
    bool leftShift = true;   // `<<` when true, `>>` when false
    long long count = 0;     // the folded, out-of-domain count
    int width = 0;           // the left operand's bit width (the domain bound)
};
// fix #6429 (§6.5, §17.14, v0.338): the walk is now TOTAL over the
// expression graph — no depth cap, only a cycle guard that terminates on a
// malformed AST and on no well-formed program. The old `depth > 64` cap
// silently skipped the check past that depth, making a real §6.5/§17.14
// violation nested 65+ hops deep compile silently.
ConstShiftDomainFault findConstShiftDomainFault(
    const ast::Expr& e,
    const std::function<std::optional<long long>(std::string_view, int)>&
        resolveIdent);

// fix #3879 (§22.12, v0.294): is `rt` an admissible declared type for a
// class-level (or enum-body) `const` (grammar A.4 `ConstDecl`)? §22.12's
// `const` paragraph after rule 2's tables requires "a primitive value type or
// `string`", and rule 2's own verdict table is stricter still on the
// primitive-or-enum row: "non-nullable primitive: ok; enum and both nullable
// forms: —" (the `string`/`string?` row states the identical non-
// nullable-ok/nullable-reject split for `string`). So the admissible set is
// exactly: `kind == Primitive`, excluding `Object` (§8's Object class is not
// itself a primitive value type; the primitive-value-type enumeration that
// excludes it is §3.1), excluding EITHER nullable form.
//
// Shared by checkTypeConsts's explicit-type-annotation check
// (TypeResolution_Checks.cpp) and ExprTypecheck's inferred-type mirror (fix
// #3856, which deliberately copied checkTypeConsts's two-clause test verbatim
// so the two admission points could not drift) — before this fix each site
// independently spelled `kind == Primitive && primitive != Object` and BOTH
// omitted the `nullable` clause the table states, so `int? / string? / <a
// nullable enum, already excluded by kind alone>` were silently accepted at
// both the explicit (`const A: int? := 1;`) and inferred (`const B := (if …
// then 1 else null);`) spellings. Routing both sites through this one
// function keeps that "one rule, two admission points" property intact going
// forward: a future change to the rule only needs to change here.
bool isAdmissibleClassConstType(const TypeRef& rt);

}  // namespace bezel::sema
