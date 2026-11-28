//! case: s27_5_9312
//! doc: spec
//! section: 27.5
//! title: an int an async method wrote across awaits reads back through a stored lambda
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9, 29.3, 30.1
//! expect: run
//! stdout: 440200
//! notes: Harvested from the #9848 review (r43-rev-c268b-9848, probe q04_int_cell_async_await). Run(h, n) is
//!   async: s := n, h.fn := lambda over s, await, s := s + 1000, await, return s + a + b (a = b = 1). The
//!   closure h.fn holds the captured cell past the producer's frame (a field store), so the cell outlives
//!   the abandoned or finished frame and every read of it must see the current value. The base failure is
//!   a use-after-free read of a released cell.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static async method Run(h: Holder, n: int): Task<int>
    var s := n;
    h.fn := lambda() => s;
    var a := await Program.Tick();
    s := s + 1000;
    var b := await Program.Tick();
    return s + a + b;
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
