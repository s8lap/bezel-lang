//! case: l4_11_9903
//! doc: stdlib
//! section: 4.11
//! title: Stack<Object>.Contains finds the pushed instance and not a distinct one
//! rule: The members that compare an argument with stored elements by `Equals` are
//!   the equality search
//! cites: 4, 4.11
//! expect: run
//! stdout: 200
//! issue: 10733
//! notes: Class Equals defaults to reference equality (§8.3 table): the pushed Cell is
//!   found (+1) and a second Cell is not (+0), so 200 in all.
module M;
import System;
public class Cell
  public v: int := 3;
end Cell;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := new Stack<Object>();
      var c := new Cell();
      s.Push(c);
      var b := s.Contains(c);
      if b then t := t + 1; end if;
      var d := new Cell();
      var h := s.Contains(d);
      if h then t := t + 1; end if;
      s.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
