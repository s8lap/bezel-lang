//! case: s27_5_9675
//! doc: spec
//! section: 27.5
//! title: an iterator with an early yield break and an else-arm lambda yields the right sum
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 29.3, 29.7
//! expect: run
//! stdout: 2300
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe
//!   q06_iter_yield_break_else_noncapture_overwrite). n = 0 yields 7 and breaks. Otherwise the field
//!   lambda is r() + 10 for n > 1 and the constant 3 for n = 1; its call is the first yield, then the
//!   field is overwritten with a lambda returning n and r() = n + 1 is yielded. n = 1 yields 3 and 2, n =
//!   2 yields 13 and 3, n = 3 yields 14 and 4. Per four passes 7 + 5 + 16 + 18 = 46; times 50 = 2300.
//!   Totals are the sum over j in 0..199 (50 passes of each n = j mod 4). Pins the observable half
//!   (stdout, no use-after-free or abort); leak bounds are residue and not asserted.
module Conf;
public class Holder
  public F: () -> int := lambda() => 0;
  public S: () -> string := lambda() => "";
end Holder;
public class Program
  public static method Gen(n: int, h: Holder): IEnumerable<int>
    var r := lambda() => n + 1;
    if n = 0 then
      yield return 7;
      yield break;
    end if;
    if n > 1 then
      h.F := lambda() => r() + 10;
    else
      h.F := lambda() => 3;
    end if;
    yield return h.F();
    h.F := lambda() => n;
    yield return r();
  end Gen;
  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      for var v in Gen(j mod 4, h) do
        total := total + v;
      end for;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
