//! case: l4_4_8435
//! doc: stdlib
//! section: 4.4
//! title: the three ADMITTED comparer forms of Array<T>.Sort keep sorting
//! rule: public method Sort(comparer: (T, T) -> int);  // in place
//! cites: 27.1.1, 27.3, 27.4, 14.5
//! expect: run
//! output: 1 2 3
//!   1 2 3
//!   1 2 3
//! issue: 8434
//! notes: The ADMITTING TWINS of #8434's rejected shapes. The formal is
//!   `(T, T) -> int` (stdlib §4.4), so a comparer with TWO parameter slots
//!   whose return slot is `int` is usable at it (spec §27.1.1 — the slot
//!   count must match; §27.3 — the return slot must equal the target's or
//!   implicitly convert to it, §5.1). The lambda's two parameters take the
//!   element type T (spec §14.5 phase 2, §27.4), whether or not the
//!   annotation is written. A NAMED STATIC METHOD REFERENCE of the formal's
//!   own type is a formed value and is judged as one (§27.1.1). The first
//!   row is the typed two-parameter lambda, the second the un-annotated one,
//!   the third the method reference.
module Conf;
public class Program
  public static method Cmp(x: int, y: int): int
    return x - y;
  end Cmp;

  public static method Main()
    var typed: Array<int> := [3, 1, 2];
    typed.Sort(lambda(x: int, y: int) => x - y);
    var untyped: Array<int> := [3, 1, 2];
    untyped.Sort(lambda(x, y) => x - y);
    var methodref: Array<int> := [3, 1, 2];
    methodref.Sort(Program.Cmp);
    Console.WriteLine($"{typed[0]} {typed[1]} {typed[2]}");
    Console.WriteLine($"{untyped[0]} {untyped[1]} {untyped[2]}");
    Console.WriteLine($"{methodref[0]} {methodref[1]} {methodref[2]}");
  end Main;
end Program;
