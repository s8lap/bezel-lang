//! case: s29_7_5601
//! doc: spec
//! section: 29.7
//! title: breaking out of a for over an iterator runs the iterator's finally clause
//!   before the next statement
//! rule: When a consumer stops iterating early — `break`, exception, or `using var`
//!   ending before exhaustion — the iterator is disposed.
//! cites: 28.9
//! expect: run
//! output: 1800
//! issue: 9543
//! notes: The first iteration yields 1; break disposes the iterator, running its
//!   finally, which sets h.g := lambda() => 5. total += 1, then h.g() = 5. Per
//!   i: 6; 300 iterations = 1800.
module Conf;
import System;
public class Holder
  public g: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    try
      yield return 1;
      yield return 2;
    finally
      h.g := lambda() => 5;
    end try;
  end Gen;
  public static method Main(): int
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 300 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        break;
      end for;
      total := total + h.g();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
