// fix #9392 (stdlib §3.3 / §4.14 / §4.15, §9.1 / §9.4 / §17.6, v0.360): an
// assignment to a span record's OTHER POSITIONAL FIELDS (`Start` / `Buffer` /
// `Source`) compiled with only an `internal:` warning (#4045) and the store
// was silently dropped.
//
// stdlib §4.14 declares `public record Span<T>(Buffer: OwningBuffer<T>, Start:
// int, Length: int)` and `public record ReadOnlySpan<T>(Buffer:
// OwningBuffer<T>, Start: int, Length: int)`; §4.15 declares `public record
// ArraySpan<T>(Source: Array<T>, Start: int, Length: int)` and `public record
// ReadOnlyArraySpan<T>(Source: Array<T>, Start: int, Length: int)`; §3.3
// declares `public record ReadOnlyStringSpan(Source: string, Start: int,
// Length: int)`.
//
// `Start` / `Buffer` / `Source` are POSITIONAL FIELDS exactly as `Length` is,
// so their auto-generated properties are read-only — language spec §9.4:
// "Properties auto-generated from positional fields are read-only"; §9.1:
// "Public read-only properties, one per positional field, with the same names".
// A USER record's positional field is ALREADY refused with this same
// diagnostic (fix #2309); the compiler-INTRINSIC span records were not.
//
// The `with` remedy the user-record diagnostic offers is NOT repeated here:
// `s with(Start := 2)` on an intrinsic `Span<T>` silently keeps the OLD start
// (a separate defect), so naming no remedy is better than naming one that
// does not work.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P; import System;
public class Program
  public static method Main(): int
    using var b := new OwningBuffer<byte>(4);
    var s := b.AsSpan();
    s.Start := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Start` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    s.Start++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement the auto-generated property `Start` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4 / §17.6)
    s.Buffer := b;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Buffer` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    var rs := b.AsReadOnlySpan();
    rs.Start := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Start` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    rs.Buffer := b;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Buffer` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    using var a := new Array<int>();
    a.Add(7);
    var asp := a.AsSpan();
    asp.Start := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Start` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    asp.Source := a;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Source` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    var rasp := a.AsReadOnlySpan();
    rasp.Start := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Start` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    rasp.Source := a;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Source` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    var ss := "abc".AsSpan();
    ss.Start := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Start` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    ss.Source := "xyz";
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to the auto-generated property `Source` of a positional record — a record's positional-field properties are read-only (§9.1 / §9.4)
    return 0;
  end Main;
end Program;
