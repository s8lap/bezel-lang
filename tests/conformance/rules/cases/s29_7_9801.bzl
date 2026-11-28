//! case: s29_7_9801
//! doc: spec
//! section: 29.7
//! title: an abandoned iterator leaves a captured loop-local cell readable through the lambda it stored
//! rule: When a consumer stops iterating early — `break`, exception, or `using var` ending before
//!   exhaustion — the iterator is disposed.
//! cites: 29.7, 27.5, 28.9
//! expect: run
//! output: 49589
//! notes: Harvested from the #9822 review (r43-rev-c260-9822, probe q02_loop_precapture_yield).
//!   LEAK-ONLY: the leak this fix closes is not observable from stdout; the case pins the value
//!   read through the captured cell after the iterator is abandoned. Gen yields 1, 2 three
//!   times (k = n + j per pass); h.fn takes the cell of k after the first yield of a pass, and
//!   k + 10 is written before the second yield. The consumer adds each v, counts them, and
//!   breaks when the count reaches 1 + i mod 6, then adds h.fn(); a break at the first yield of
//!   the first pass leaves the previous iteration's h.fn in place. Simulating the 300
//!   iterations by hand-written model gives 49589 (the sum of the yielded values and the cell
//!   values read).
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var j := 0;
    while j < 3 do
      var k := n + j;
      yield return 1;
      h.fn := lambda() => k;
      k := k + 10;
      yield return 2;
      j := j + 1;
    end;
  end Gen;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 300 do
      var cnt := 0;
      for var v in Program.Gen(h, i) do
        total := total + v;
        cnt := cnt + 1;
        if cnt = 1 + i mod 6 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
