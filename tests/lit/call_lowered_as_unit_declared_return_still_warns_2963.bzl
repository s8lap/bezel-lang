// fix #2963 (codegen; language spec §21.7, §3/#605 permissive typing, v0.240):
// the NEGATIVE control for the sibling accept test (this dir,
// call_lowered_as_unit_no_degrade_note_2963.bzl).
//
// #2963's exemption is GATED on the callable's return type being the unit type,
// because §21.7 states the demand as a language rule: a callable with a return
// type that yields a VALUE wants one, so an arrow body that produced none there
// IS a real degrade and must keep saying so. Widening the exemption to "any
// arrow body" would silence that, which is the exact shape of mistake #2966
// records the counterexample for — so it is pinned here rather than left to
// review.
//
// fix #3434 (§4.7 / §21.7, v0.283) narrowed how that gate is SPELLED without
// changing what this file pins. It used to be `arrowBodyLoweredAsUnit`'s
// `!declRet` — a test on whether a return type was WRITTEN — which silenced
// nothing here (`: int` is written) but wrongly warned on `: ()`, a written
// return type that §4.7 makes the SAME type as writing none. The gate now asks
// sema's own authority (`sema::ascribedReturnTypeProducesValue`, which
// `ExprTC::returnsValue` also calls) whether the resolved return type produces a
// value. `: int` does, so this file's CHECK is unchanged — and its sharper
// sibling, arrow_body_nullable_unit_return_still_warns_3434.bzl, pins the
// `()?` case the new gate must also keep warning on.
//
// The degrading body is an INDEXER read `x[0]` on a bare type parameter `T`:
// §3.6 rule 2 / §14.2 leave a bare type parameter's member set open, so sema
// ADMITS the read, while the monomorphized clone at `T = int` has no indexer
// to dispatch to — so the arrow body reaches the #2491 site with no value and
// no IR emitted — "declined", not "lowered as unit".  `Get` is CALLED, because
// an uninstantiated class's body is never emitted and the note would then be
// absent for a reason that has nothing to do with this fix.
//
// ⚠ THE TRIGGER WAS RE-BASED BY fix #7973 (§8.1, v0.350). The degrading body
// used to be `o.Anything()` on an `Object` receiver — the §3/#605 permissive
// surface. §8.1 declares the root `Object`'s public surface ("The declaration
// above defines the public surface"), and §26.5 resolves a member against the
// receiver's declared type, so that shape is now a COMPILE ERROR and never
// reaches codegen. The subject of this case — #2963's gate — is unchanged.
//
// ⚠ THE TRIGGER WAS RE-BASED AGAIN BY fix #10591 (§14.1, §3.6 rule 2,
// v0.361). The re-based program above was a generic METHOD of a
// NON-generic class, called with an INFERRED type argument (`c.Get(1)`).
// MEASURED on the base (r30-c1), that call does NOT bind a monomorphised
// clone at all: the IR shows `bz$M.C$Main` calling the ERASED TEMPLATE
// `bz$M.C$Get` (whose `T` parameter is the `i32` placeholder) directly —
// so the ONLY body the compiler emitted for `Get` was the UNSPECIALISED
// TEMPLATE, and the note this file pinned was the TEMPLATE's dead copy.
//
// fix #10591 established that the dead template's ARROW-BODY degrade must be
// SILENT — the same gate #10577 put on the RETURN-statement twin — so the
// template's copy of this note is gone, and this file would have pinned
// nothing but dead code.
//
// ⇒ THE TRIGGER IS NOW THE LIVE MONOMORPHISED CLONE. `Get` is VIRTUAL, so
// the live dispatch builds the per-instantiation clone `C$Get$spec` (the
// IR shows it next to the template), and the clone's own arrow body — the
// same `x[0]` on a bare `T`, now bound at `T = int` — DECLINES for the
// same reason the template's did: an `int` has no indexer to dispatch to.
// That degrade IS live code, so its note must keep being emitted — the
// subject of this case is unchanged (#2963's gate: a callable whose
// DECLARED return type produces a VALUE must keep saying so when its arrow
// body produced none), only the shape that reaches it moved, to the one
// legal shape that still does.
//
// MEASURED: on the base this program emits TWO #2491 lines (the dead
// TEMPLATE's copy and the live CLONE's copy); with fix #10591 it emits
// exactly ONE — the live one. The DEAD template's silence is pinned by the
// sibling cases this dir/:
// tests/lit/generic_template_arrow_body_no_internal_degrade_10591.bzl and
// tests/lit/generic_template_expression_getter_no_internal_degrade_10591.bzl.
//
// RUN: %bezelc -c %s 2>&1 | FileCheck %s

module M;
class C
  public virtual method Get<T>(x: T): int => x[0];
  public static method Main(): int
    using var c := new C();
    return c.Get<int>(1);
  end Main;
end C;

// CHECK: internal: return-value expression failed to lower to a value
// CHECK-SAME: #2491
