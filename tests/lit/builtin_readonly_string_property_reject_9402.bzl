// fix #9402 (stdlib §9.6, §23.3 / §23.4 / §17.6, v0.360): an assignment to a
// `string`'s read-only `IsEmpty` / `IsAscii`, and a write through the §9.6
// `string` indexer, compiled with only an `internal:` warning (#4045) — or
// with NO diagnostic at all — and the store was silently dropped.
//
// stdlib §9.6 declares, on `String`:
//
//   public pure readonly property Length: int;            // l.5435
//   public pure readonly property IsEmpty: bool;          // l.5436
//   public pure readonly property IsAscii: bool;          // l.5437
//   public pure readonly property [i: int]: char;          // l.5438
//   public pure readonly property [r: Range<int>]: string; // l.5474
//
// — FIVE `readonly property` declarations, all GET-ONLY. Language spec §23.3
// makes a property with no setter read-only ("A read-only property in block
// form omits `set`"), §23.4 makes an indexer "a property whose name is
// replaced by `[parameters]`" (and a `readonly` indexer exposes "only a
// getter"), and §17.6 says "Read-only locations cannot be incremented", so
// every spelling below is a compile error.
//
// `Length` was already refused (#9214 / #9250 / #9271 / #9272). The other
// four declarations were not: the `string` primitive's members are typed as
// INTRINSICS, so they carry NO PropertySymbol and every symbol-keyed rule in
// `ExprTC::checkPropertyWriteTarget` was skipped. The write then reached
// codegen, where a builtin member has no lvalue address to store into — the
// store was DROPPED and the program compiled with exit 0.
//
// The RECEIVER'S NULLABILITY does not change that: the question is about the
// WRITE TARGET, not the receiver (#9271's reading, §23.3 / §17.6). A nullable
// receiver adds §7.4's own question (an unnarrowed member access on a
// nullable value is a compile error too), which this check does not answer —
// the compiler raises no §7.4 diagnostic for a member access on a nullable
// receiver in this family.
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P; import System;
public class Program
  public static method Main(): int
    var s: string := "abc";
    s.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    s.IsAscii := false;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsAscii` — it has no setter (§23.3)
    s.IsEmpty++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement read-only property `IsEmpty` — it has no setter (§17.6 / §23.3)
    s.IsAscii--;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement read-only property `IsAscii` — it has no setter (§17.6 / §23.3)
    var t: string? := "abc";
    t.IsEmpty := true;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    t.IsAscii := false;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsAscii` — it has no setter (§23.3)
    if t <> null then
      t.IsEmpty := true;
      // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsEmpty` — it has no setter (§23.3)
    end;
    var c: String := "abc";
    c.IsAscii := false;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `IsAscii` — it has no setter (§23.3)
    s[0] := 'x';
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign through a `string` indexer — it is read-only and declares no setter (§9.6 / §23.3 / §23.4)
    s[0..2] := "xy";
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign through a `string` indexer — it is read-only and declares no setter (§9.6 / §23.3 / §23.4)
    s[0]++;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot increment/decrement through a `string` indexer — it is read-only and declares no setter (§9.6 / §17.6 / §23.3 / §23.4)
    return 0;
  end Main;
end Program;
