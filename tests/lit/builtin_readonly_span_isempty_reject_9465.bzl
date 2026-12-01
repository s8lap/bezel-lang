// fix #9465 (stdlib §3.3 / §4.14 / §4.15, §23.3 / §17.6, v0.361): an
// assignment to a span record's read-only `IsEmpty` compiled, and codegen
// DROPPED the store (the `internal:` #4045 warning) — the increment spelling
// printed NOTHING at all.
//
// stdlib §4.14 declares, on `Span<T>` and on `ReadOnlySpan<T>`:
//
//   public property IsEmpty: bool => Length = 0;
//
// stdlib §4.15 declares the same on `ArraySpan<T>` / `ReadOnlyArraySpan<T>`,
// and stdlib §3.3 declares it on `ReadOnlyStringSpan`:
//
//   public pure property IsEmpty: bool => Length = 0;
//
// An EXPRESSION-BODIED property has no setter, so every one of them is
// GET-ONLY: spec §23.2 ("Expression-bodied read-only properties") says
// "read-onlyness is already expressed by the shape" on that form, language
// spec §23.3 is the ordinary read-only-property rule the diagnostic cites
// ("A read-only property in block form omits `set`"), and §17.6 adds
// "Read-only locations cannot be incremented." None of them is an assignable
// location.
//
// The span family's members are typed as INTRINSICS, so they carry NO
// PropertySymbol and every symbol-keyed rule in
// `ExprTC::checkPropertyWriteTarget` was skipped; the write reached codegen,
// where a builtin member has no lvalue address to store into.
//
// §9.8's `Range<T>` is the same defect and the same rule, and is ALREADY
// rejected on this base (#9480's declaration-table rule + #9497's
// `Range`/`IsEmpty` row) — with the very same diagnostic this file checks.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module M; import System.Collections.Generic;
public class Program
  public static method Main(): int
    using var b := new OwningBuffer<byte>(4);
    var s := b.AsSpan();
    s.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    var t := b.AsReadOnlySpan();
    t.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    var a := new Array<int>();
    a.Add(7);
    var u := a.AsSpan();
    u.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    var v := a.AsReadOnlySpan();
    v.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    var w := "abc".AsSpan();
    w.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    s.IsEmpty++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement read-only property `IsEmpty` — it has no setter (§17.6 / §23.3)
    return 0;
  end Main;
end Program;
