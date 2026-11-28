//! case: s29_7_9803
//! doc: spec
//! section: 29.7
//! title: an abandoned iterator whose finally clause reads a captured local runs it once on a live cell
//! rule: When a consumer stops iterating early — `break`, exception, or `using var` ending before
//!   exhaustion — the iterator is disposed.
//! cites: 29.7, 27.5, 28.9
//! expect: run
//! output: 900
//! notes: Harvested from the #9822 review (r43-rev-c260-9822, probe
//!   q08_frame_last_holder_finally_reads). LEAK-ONLY: the leak this fix closes is not
//!   observable from stdout; the case pins the value read through the captured cell after the
//!   iterator is abandoned. Gen stores a lambda over k in h.fn, then yields inside a try whose
//!   finally clause reads k; the consumer replaces h.fn with `lambda() => 1` after its first v,
//!   so the iterator frame is the last holder of k's cell when it is abandoned and the finally
//!   clause runs per 29.7. Even i breaks at v = 1 (total + 1), odd i breaks at v = 2 (total + 1
//!   + 2); h.fn() is then always 1. 150*(1 + 1) + 150*(3 + 1) = 900. The finally clause prints
//!   nothing (Write("") and a never-true k < 0 test).
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
  public g: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var k := n;
    h.fn := lambda() => k;
    try
      k := k + 1;
      yield return 1;
      k := k + 1;
      yield return 2;
    finally
      Console.Write("");
      h.g := lambda() => 0;
      if k < 0 then Console.WriteLine("neg"); end if;
    end try;
    yield return k;
  end Gen;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 300 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        h.fn := lambda() => 1;
        if v = 1 + i mod 2 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
