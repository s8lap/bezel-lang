//! case: s27_5_9314
//! doc: spec
//! section: 27.5
//! title: a written string and int an async method captured read back through a stored lambda
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9, 29.3, 30.1
//! expect: run
//! stdout: 443180
//! notes: Harvested from the #9848 review (r43-rev-c268b-9848, probe q06_string_and_int_cells_async_await).
//!   Run is async: s := "x" + n, k := n, h.fn := lambda over both, await, s := s + "yyyy", k := k + 1000,
//!   await, return s.Length + k + a + b. The closure h.fn holds the captured cell past the producer's
//!   frame (a field store), so the cell outlives the abandoned or finished frame and every read of it
//!   must see the current value. The base failure is a use-after-free read of a released cell.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Run(h: Holder, n: int): Task<int>
    var s := "x" + n.ToString();
    var k := n;
    h.fn := lambda() => s.Length + k;
    var a := await Program.Tick();
    s := s + "yyyy";
    k := k + 1000;
    var b := await Program.Tick();
    return s.Length + k + a + b;
  end Run;

  public static method Main()
    using var h := new Holder();
    var t := 0;
    var i := 0;
    while i < 200 do
      var r := Program.Run(h, i).Result;
      t := t + r;
      t := t + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
  end Main;
end Program;
