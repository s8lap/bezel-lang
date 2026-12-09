//! case: s26_5_8451
//! doc: spec
//! section: 26.5
//! title: an extension on IEnumerable<T> reaches a Range receiver, ascending, descending, empty and exclusive
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type
//! cites: 16.3, 26.4
//! expect: run
//! output: 10
//!   4
//!   0
//!   4
//!   3
//!   6
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). Counts values yielded by the range's enumerator (stdlib 9.8: from Start to End by Step).
module Conf;
// trace: (1..10): inclusive 1..10 yields 10 values. (10..1 step -3): 10, 7, 4, 1 yield 4. (5..1): the lower bound exceeds the upper in the direction of iteration, so empty, 0. (1..<5): exclusive upper bound, 1..4 yield 4. r = 2..4 yields 3, and two calls on r add to 6.
extension IEnumerable<T>
  public method Cnt(): int
    var n := 0;
    for var x in this do n := n + 1; end for;
    return n;
  end Cnt;
end;
public class C
  public static method Main(): int
    Console.WriteLine((1..10).Cnt());
    Console.WriteLine((10..1 step -3).Cnt());
    Console.WriteLine((5..1).Cnt());
    Console.WriteLine((1..<5).Cnt());
    var r: Range<int> := 2..4;
    Console.WriteLine(r.Cnt());
    Console.WriteLine(r.Cnt() + r.Cnt());
    return 0;
  end Main;
end C;
