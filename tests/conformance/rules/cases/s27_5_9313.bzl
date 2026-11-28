//! case: s27_5_9313
//! doc: spec
//! section: 27.5
//! title: a written string and int an iterator captured read back through a stored lambda after a break
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9, 29.3, 30.1
//! expect: run
//! stdout: 442580
//! notes: Harvested from the #9848 review (r43-rev-c268b-9848, probe q05_string_and_int_cells_iter_break). Gen
//!   captures a written string s and a written int k in one lambda (s.Length + k); the second element is
//!   read after s := "bbbb" + n and k := k + 1000, and the loop breaks there. The closure h.fn holds the
//!   captured cell past the producer's frame (a field store), so the cell outlives the abandoned or
//!   finished frame and every read of it must see the current value. The base failure is a use-after-free
//!   read of a released cell.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a" + n.ToString();
    var k := n;
    h.fn := lambda() => s.Length + k;
    yield return 1;
    s := "bbbb" + n.ToString();
    k := k + 1000;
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
