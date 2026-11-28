// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// issue #9564 — stdlib §5 (v0.360) declares `ThenBy` / `ThenByDescending`
// only in `public extension IOrderedEnumerable<T>`, the type `OrderBy` /
// `OrderByDescending` return; there is no `ThenBy` on `IEnumerable<T>` or
// `Array<T>`, so the call names no member (§26.5 rule 1). A plain IEnumerable<int> local; ThenByDescending.

module Conf; public class Program public static method Main() var a := new Array<int>(); a.Add(5); using var e: IEnumerable<int> := a.Where(lambda(x) => x > 0); Console.WriteLine(e.ThenByDescending(lambda(x) => x).Count()); end Main; end Program;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}: no member `ThenByDescending` on this receiver (stdlib §5): `ThenByDescending` is declared only on `IOrderedEnumerable<T>`
