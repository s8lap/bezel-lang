// fix #9271 (stdlib §9.6 / §3.1 / §4.14 / §4.19, §7.4 / §23.3 / §17.6,
// v0.360): an assignment to a NULLABLE string's / StringBuilder's /
// OwningBuffer<T>'s / FrozenArray<T>'s read-only `Length` compiled with only an
// `internal:` warning (#4045) and the store was silently dropped.
//
// stdlib §9.6 declares `public pure readonly property Length: int;` on
// `String`; stdlib §3.1 declares `public readonly property Length: int;` on
// `StringBuilder`; stdlib §4.14 declares `public pure readonly property
// Length: int;` on `OwningBuffer<T>`; stdlib §4.19 declares `public readonly
// property Length: int;` on `FrozenArray<T>` — four GET-ONLY properties.
// Language spec §23.3 makes a property with no setter read-only ("A read-only
// property in block form omits `set`"), §23.1 admits a `readonly`
// auto-property's assignment only in a field initializer or a constructor of
// the declaring type (which none of these compiler-intrinsic types has), and
// §17.6 says "Read-only locations cannot be incremented", so every spelling
// below is a compile error.
//
// THE RECEIVER'S NULLABILITY DOES NOT CHANGE THAT: the question is about the
// WRITE TARGET (`Length` is get-only, so it is not an assignable location),
// not about the receiver. A nullable receiver adds §7.4's own question (an
// unnarrowed member access on a nullable value is a compile error too), which
// this check does not answer — the compiler raises no §7.4 diagnostic for a
// member access on a nullable receiver in this family.
//
// The diagnostic is the compiler's ORDINARY read-only-property one — the same
// text a user get-only property gets.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P; import System;
public class Program
  public static method Main(): int
    var t: string? := "abc";
    t.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    t.Length += 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    t.Length++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement read-only property `Length` — it has no setter (§17.6 / §23.3)
    var sb: StringBuilder? := new StringBuilder();
    sb.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    using var b: OwningBuffer<byte>? := new OwningBuffer<byte>(4);
    b.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    var f: FrozenArray<int>? := FrozenArray<int>.From([1, 2, 3]);
    f.Length := 3;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    if t <> null then
      t.Length := 3;
      // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Length` — it has no setter (§23.3)
    end;
    return 0;
  end Main;
end Program;
