//! case: s27_5_9315
//! doc: spec
//! section: 27.5
//! title: a string an iterator rewrote and a stored lambda captures reads the new content after a break
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9, 29.3, 30.1
//! expect: run
//! stdout: 2270
//! notes: Harvested from the #9848 review (r43-rev-c268b-9848, probe
//!   corpus-candidates/c01_iterator_break_replaced_string_field_capturer). Gen stores a lambda over its
//!   string local s into h.fn, yields s.Length, writes s := "bbbb" + n and yields h.fn(); the loop breaks
//!   on any element greater than 3. The closure h.fn holds the captured cell past the producer's frame (a
//!   field store), so the cell outlives the abandoned or finished frame and every read of it must see the
//!   current value. The base failure is a use-after-free read of a released cell.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var s := "a" + n.ToString();
    h.fn := lambda() => s.Length;
    yield return s.Length;
    s := "bbbb" + n.ToString();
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
        if v > 3 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
  end Main;
end Program;
