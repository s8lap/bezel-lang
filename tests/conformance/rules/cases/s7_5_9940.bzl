//! case: s7_5_9940
//! doc: spec
//! section: 7.5
//! title: a null-conditional Add over a borrowing IList performs on a non-null receiver and skips a null one
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 22.5
//! expect: run
//! output: 4 0
//! notes: Harvested from the #8679 review (r43-rev-m164-8679, admitting twin admitting_ilist_add). stdlib 4.1
//!   declares IList<T> over ICollection<T>, whose Add the `.` spelling performs on an array-backed list; the
//!   `?.` spelling resolves the member as `x.M` does and so performs it too. The null arm proves the argument
//!   expression of a skipped suffix is not evaluated (7.5 Evaluation), so `k.calls` stays 0.
module Conf;

public class Counter
  public calls: int := 0;
  public method Next(): int
    calls := calls + 1;
    return 41;
  end Next;
end Counter;

public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var k := new Counter();
    var c: IList<int>? := a;
    c?.Add(4);
    var n: IList<int>? := null;
    n?.Add(k.Next());
    Console.WriteLine($"{a.Count} {k.calls}");
  end Main;
end Program;
