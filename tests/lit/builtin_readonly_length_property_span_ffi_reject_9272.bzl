// fix #9272 (stdlib §3.3 / §4.14 / §4.15 / §10.1 / §10.2 / §10.3, §9.1 /
// §9.4 / §23.3, v0.360): an assignment to a compiler-INTRINSIC span record's
// / an FFI-boundary head's read-only `Length` compiled with only an
// `internal:` warning (#4045) and the store was silently dropped.
//
// TWO RULES, TWO DIAGNOSTICS.
//
// (1) stdlib §4.14 declares `public record Span<T>(Buffer: OwningBuffer<T>,
// Start: int, Length: int)` and `public record ReadOnlySpan<T>(Buffer:
// OwningBuffer<T>, Start: int, Length: int)`; §4.15 declares `public record
// ArraySpan<T>(Source: Array<T>, Start: int, Length: int)` and `public record
// ReadOnlyArraySpan<T>(Source: Array<T>, Start: int, Length: int)`; §3.3
// declares `public record ReadOnlyStringSpan(Source: string, Start: int,
// Length: int)`. `Length` is a POSITIONAL FIELD, so its auto-generated
// property is read-only — language spec §9.4: "Properties auto-generated from
// positional fields are read-only", §9.1: "Public read-only properties, one per
// positional field, with the same names". A USER record's positional field is
// ALREADY refused with this same diagnostic; the compiler-INTRINSIC span
// records were not.
//
// (2) stdlib §10.1 declares `public readonly property Length: int;` on
// `CString`; §10.2 on `WString`; §10.3 on `RawBytes`. Language spec §23.3
// makes a property with no setter read-only ("A read-only property in block
// form omits `set`") and §17.6 says "Read-only locations cannot be
// incremented", so these take the compiler's ORDINARY read-only-property
// diagnostic — byte-identical to #9250's.
//
// The `with` remedy the user-record diagnostic offers is NOT repeated here:
// `s with(Length := 2)` on an intrinsic `Span<T>` compiles and runs but
// silently keeps the OLD length (a separate defect), so naming no remedy is
// better than naming one that does not work.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P; import System;
public class Program
  public static method Main(): int
    using var b := new OwningBuffer<byte>(4);
    var s := b.AsSpan();
    s.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Length` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    s.Length++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement the auto-generated property `Length` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4 / §17.6)
    var rs := b.AsReadOnlySpan();
    rs.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Length` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    using var a := new Array<int>();
    a.Add(7);
    var asp := a.AsSpan();
    asp.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Length` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    var rasp := a.AsReadOnlySpan();
    rasp.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Length` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    var ss := "abc".AsSpan();
    ss.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Length` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    var c := new CString("hi");
    c.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    c.Length++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement read-only property `Length` — it has no setter (§17.6 / §23.3)
    var w := new WString("hi");
    w.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    using var rb := new RawBytes(4);
    rb.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    return 0;
  end Main;
end Program;
