//! case: s27_5_9674
//! doc: spec
//! section: 27.5
//! title: an iterator overwriting a field's escaping lambda yields the right sum
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 29.3, 29.7
//! expect: run
//! stdout: 1850
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe q05_iter_taken_branch_overwrite). r
//!   reads n + 1. For n > 1 the first yield is the field lambda's r() + 10 = n + 11. The field is then
//!   overwritten with a lambda returning n and the last yield is r() = n + 1. Per pass: n = 0 yields 1, n
//!   = 1 yields 2, n = 2 yields 13 and 3, n = 3 yields 14 and 4. Per four passes 1 + 2 + 16 + 18 = 37;
//!   times 50 = 1850. Totals are the sum over j in 0..199 (50 passes of each n = j mod 4). Pins the
//!   observable half (stdout, no use-after-free or abort); leak bounds are residue and not asserted.
module Conf;
public class Holder
  public F: () -> int := lambda() => 0;
  public S: () -> string := lambda() => "";
end Holder;
public class Program
  public static method Gen(n: int, h: Holder): IEnumerable<int>
    var r := lambda() => n + 1;
    if n > 1 then
      h.F := lambda() => r() + 10;
      yield return h.F();
    end if;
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
