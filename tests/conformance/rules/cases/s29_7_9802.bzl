//! case: s29_7_9802
//! doc: spec
//! section: 29.7
//! title: an abandoned iterator does not box a capture it never reached, and an earlier lambda stays readable
//! rule: When a consumer stops iterating early — `break`, exception, or `using var` ending before
//!   exhaustion — the iterator is disposed.
//! cites: 29.7, 27.5, 28.9
//! expect: run
//! output: 45900
//! notes: Harvested from the #9822 review (r43-rev-c260-9822, probe
//!   q05_resume_then_untaken_capture). LEAK-ONLY: the leak this fix closes is not observable
//!   from stdout; the case pins the value read through the captured cell after the iterator is
//!   abandoned. Gen yields 1, then (only for even n) stores a lambda over k, adds 1 to k, then
//!   yields 2. The consumer adds v and breaks at v = 2, so total gains 3 per pass (900). For
//!   even n the lambda reads k = n + 1; for odd n h.fn is still the previous even pass's
//!   lambda, whose cell holds (i - 1) + 1 = i. Even i in 0..298 add i + 1 (sum 22350 + 150 =
//!   22500); odd i in 1..299 add i (sum 22500). 900 + 22500 + 22500 = 45900.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    var k := n;
    yield return 1;
    if n mod 2 = 0 then
      h.fn := lambda() => k;
    end if;
    k := k + 1;
    yield return 2;
    yield return 3;
  end Gen;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 300 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        if v = 2 then break; end if;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
