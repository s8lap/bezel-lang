//! case: l4_4_8434
//! doc: stdlib
//! section: 4.4
//! title: a throw-expression body is admitted as the Sort comparer
//! rule: public method Sort(comparer: (T, T) -> int);  // in place
//! cites: 17.12, 27.3, 27.1.1
//! expect: run
//! stdout: caught
//! issue: 8434
//! notes: A `throw` expression has the bottom type, assignable to any
//!   expected type (spec §17.12), so a lambda whose body is a throw
//!   expression fits a `(T, T) -> int` slot exactly as it fits a user
//!   function-typed parameter (corpus s17_12_7201). The comparer throwing
//!   mid-sort is the stdlib §4.4 sorting-contract clause (3), which
//!   propagates the exception and leaves the collection holding exactly the
//!   original elements. Over-rejection guard for the #8434 arity/return
//!   check. Harvested as l4_4_8434_c by the rev-m67 review; the corpus id
//!   grammar (<s|l><section>_<NNNN>) admits no letter suffix, so the case is
//!   banked under the id for its own issue.
module Conf;
public class Program
  public static method Main()
    var a: Array<int> := [3, 1, 2];
    try
      a.Sort(lambda(x, y) => throw new InvalidOperationException("boom"));
    catch
      InvalidOperationException => Console.WriteLine("caught"),
    end try;
  end Main;
end Program;
