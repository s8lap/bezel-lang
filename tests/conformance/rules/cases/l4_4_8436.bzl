//! case: l4_4_8436
//! doc: stdlib
//! section: 4.4
//! title: the ADMITTED Sorted(comparer) copy-form and the ?.Sort spelling
//! rule: public method Sorted(comparer: (T, T) -> int): owned Array<T>;  // fresh sorted copy
//! cites: 7.5, 27.1.1, 27.3, 27.4
//! expect: run
//! output: 1 2 3
//!   1 2 3
//! issue: 8434
//! notes: The ADMITTING TWINS of #8434's rejected shapes, on the other two
//!   spellings the formal is declared on. `Sorted(comparer)` takes the SAME
//!   formal `(T, T) -> int` (stdlib §4.4) and returns a fresh sorted copy;
//!   `x?.M` is the null-conditional spelling of the same member (spec §7.5)
//!   and takes the same formal. A comparer with the formal's TWO parameter
//!   slots and an `int` return slot is usable at both (spec §27.1.1 /
//!   §27.3). The FIRST row is the copy-form: it sorts a COPY, so the
//!   receiver keeps its own order; the SECOND row is the in-place `?.Sort`.
module Conf;
public class Program
  public static method Main()
    var a: Array<int> := [3, 1, 2];
    using var b := a.Sorted(lambda(x, y) => x - y);
    Console.WriteLine($"{b[0]} {b[1]} {b[2]}");
    var c: Array<int> := [3, 1, 2];
    var n: Array<int>? := c;
    n?.Sort(lambda(x, y) => x - y);
    Console.WriteLine($"{c[0]} {c[1]} {c[2]}");
  end Main;
end Program;
