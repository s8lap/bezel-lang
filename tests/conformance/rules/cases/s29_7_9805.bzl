//! case: s29_7_9805
//! doc: spec
//! section: 29.7
//! title: an abandoned iterator leaves a for-loop local's cell readable through the stored lambda
//! rule: When a consumer stops iterating early — `break`, exception, or `using var` ending before
//!   exhaustion — the iterator is disposed.
//! cites: 29.7, 27.5, 28.9
//! expect: run
//! output: 45450
//! notes: Harvested from the #9822 review (r43-rev-c260-9822, probe
//!   q16_for_var_captured_in_iterator). LEAK-ONLY: the leak this fix closes is not observable
//!   from stdout; the case pins the value read through the captured cell after the iterator is
//!   abandoned. Gen walks [n, n+1, n+2]; per element it stores a lambda over y = x, then writes
//!   y + 1 and yields 1. The consumer counts v and breaks at c = 1 + i mod 3, so the last
//!   stored cell is the (c)th element's y, which is n + c at the yield. h.fn() = i + 1 + i mod
//!   3. Sum over i in 0..299: 44850 + 300 + 300 = 45450 (the consumer's own count c is not
//!   added to total).
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var xs: Array<int> := [n, n + 1, n + 2];
    for var x in xs do
      var y := x;
      h.fn := lambda() => y;
      y := y + 1;
      yield return 1;
    end for;
  end Gen;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 300 do
      var c := 0;
      for var v in Program.Gen(h, i) do
        c := c + 1;
        if c = 1 + i mod 3 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
