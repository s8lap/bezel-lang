//! case: s27_5_9310
//! doc: spec
//! section: 27.5
//! title: an int an iterator wrote and a stored lambda captures reads back after a break
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9, 29.3, 30.1
//! expect: run
//! stdout: 459700
//! notes: Harvested from the #9848 review (r43-rev-c268b-9848, probe q01_int_cell_iter_break). Gen(h, n)
//!   stores a lambda over its written local s into h.fn, yields s, writes s := n + 1000 and yields
//!   h.fn(); the for loop breaks on the second element (v > 500). The closure h.fn holds the captured
//!   cell past the producer's frame (a field store), so the cell outlives the abandoned or finished frame
//!   and every read of it must see the current value. The base failure is a use-after-free read of a
//!   released cell.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := n;
    h.fn := lambda() => s;
    yield return s;
    s := s + 1000;
    yield return h.fn();
    yield return 7;
  end Gen;

  public static method Main()
    var total := 0;
    using var h := new Holder();
    var i := 0;
    while i < 200 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        if v > 500 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
  end Main;
end Program;
