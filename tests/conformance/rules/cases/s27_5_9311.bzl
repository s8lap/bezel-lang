//! case: s27_5_9311
//! doc: spec
//! section: 27.5
//! title: the same int through an async iterator reads back through the stored lambda after a break
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9, 29.3, 30.1
//! expect: run
//! stdout: 459700
//! notes: Harvested from the #9848 review (r43-rev-c268b-9848, probe q02_int_cell_async_iter_break). The same
//!   shape in an async iterator (IAsyncEnumerable<int>) consumed by `await for`, which breaks on the
//!   second element. The closure h.fn holds the captured cell past the producer's frame (a field store),
//!   so the cell outlives the abandoned or finished frame and every read of it must see the current
//!   value. The base failure is a use-after-free read of a released cell.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class It
  public static async method Gen(h: Holder, n: int): IAsyncEnumerable<int>
    var s := n;
    h.fn := lambda() => s;
    yield return s;
    s := s + 1000;
    yield return h.fn();
    yield return 7;
  end Gen;
end It;

public class Program
  public static async method Main(): Task<int>
    var total := 0;
    using var h := new Holder();
    var i := 0;
    while i < 200 do
      await for var v in It.Gen(h, i) do
        total := total + v;
        if v > 500 then break; end if;
      end;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
