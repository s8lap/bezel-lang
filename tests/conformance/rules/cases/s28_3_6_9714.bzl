//! case: s28_3_6_9714
//! doc: spec
//! section: 28.3.6
//! title: an IEnumerator parameter returned under an unmarked IEnumerator return is rejected
//! rule: Returning a **borrow** — a bare field or property read, a plain parameter, a captured binding —
//!   is a compile error
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe r04). IEnumerator<T> is one of the
//!   mint-announcing heads, so a plain parameter of that type returned unmarked is a borrow returned.
//!   Base: heap-use-after-free.
module Conf;

public class Program
  public static method P(e: IEnumerator<int>): IEnumerator<int> => e;

  public static method Main(): int
    var xs: Array<int> := [3, 1, 4];
    using var e := xs.GetEnumerator();
    var e2 := P(e);
    var n := 0;
    while e2.MoveNext() do n += e2.Current; end while;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
