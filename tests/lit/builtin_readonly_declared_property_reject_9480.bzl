// fix #9480 (stdlib §4.4 / §2.5 / §9.8 / §3.2 / §8.1, §23.3 / §17.6,
// v0.360): an assignment to a built-in head's READ-ONLY DECLARED property
// compiled with only an `internal:` warning (#4045) and the store was silently
// dropped.
//
// stdlib §4.4 declares, on `Array<T>`:
//
//   public pure readonly property Count: int;
//   public pure readonly property Capacity: int;
//
// stdlib §2.5 declares, on `DateTime`:
//
//   public readonly property Year: int;
//
// stdlib §9.8 declares, on `Range<T>`:
//
//   public readonly property Start: T?;
//
// stdlib §3.2 declares, on `Encoding`:
//
//   public static readonly property UTF8: Encoding;
//
// stdlib §8.1 declares, on `Stopwatch`:
//
//   public readonly property Elapsed: TimeSpan;
//
// Every one of those is a GET-ONLY property, so none of them is an assignable
// location: language spec §23.3 makes a property with no setter read-only and
// §17.6 says "Read-only locations cannot be incremented".
//
// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s

module P; import System; import System.Diagnostics;
public class Program
  public static method Main(): int
    var a := new Array<int>(3);
    a.Count := 5;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Count` — it has no setter (§23.3)
    var d := new DateTime(2020, 1, 1);
    d.Year := 2000;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Year` — it has no setter (§23.3)
    var r := 1..5;
    r.Start := 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Start` — it has no setter (§23.3)
    Encoding.UTF8 := Encoding.UTF16;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `UTF8` — it has no setter (§23.3)
    using var sw := new Stopwatch();
    sw.Elapsed := new TimeSpan(0, 0, 1);
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: cannot assign to read-only property `Elapsed` — it has no setter (§23.3)
    return 0;
  end Main;
end Program;
