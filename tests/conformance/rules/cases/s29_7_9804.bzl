//! case: s29_7_9804
//! doc: spec
//! section: 29.7
//! title: an abandoned iterator leaves a captured parameter cell readable through the lambda it stored
//! rule: When a consumer stops iterating early — `break`, exception, or `using var` ending before
//!   exhaustion — the iterator is disposed.
//! cites: 29.7, 27.5, 28.9
//! expect: run
//! output: 45450
//! notes: Harvested from the #9822 review (r43-rev-c260-9822, probe q09_captured_param). LEAK-ONLY:
//!   the leak this fix closes is not observable from stdout; the case pins the value read
//!   through the captured cell after the iterator is abandoned. Gen stores `lambda() => n`,
//!   then adds 1 to n and yields 1; the consumer adds 1 and breaks, so each pass adds 1 and
//!   then h.fn() = i + 1. Total = 300 + sum(i + 1 for i in 0..299) = 300 + 45150 = 45450.
module Conf;

public class Holder
  public fn: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Gen(h: Holder, n: int): IEnumerable<int>
    h.fn := lambda() => n;
    n := n + 1;
    yield return 1;
    n := n + 1;
    yield return 2;
  end Gen;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    var i := 0;
    while i < 300 do
      for var v in Program.Gen(h, i) do
        total := total + v;
        break;
      end for;
      total := total + h.fn();
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
