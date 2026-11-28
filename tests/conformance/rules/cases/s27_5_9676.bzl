//! case: s27_5_9676
//! doc: spec
//! section: 27.5
//! title: an iterator's string local captured on a taken branch and released is read intact
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 29.3, 29.7
//! expect: run
//! stdout: 700
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe q07_iter_string_taken_branch_overwrite).
//!   s is "a" followed by n, two characters. For n > 1 the first yield is the Length of s + "x" = 3. The
//!   field is then overwritten and s.Length = 2 is yielded. n = 0, 1 yield 2; n = 2, 3 yield 3 and 2. Per
//!   four passes 2 + 2 + 5 + 5 = 14; times 50 = 700. Totals are the sum over j in 0..199 (50 passes of
//!   each n = j mod 4). Pins the observable half (stdout, no use-after-free or abort); leak bounds are
//!   residue and not asserted.
module Conf;
public class Holder
  public F: () -> int := lambda() => 0;
  public S: () -> string := lambda() => "";
end Holder;
public class Program
  public static method Gen(n: int, h: Holder): IEnumerable<int>
    var s := $"a{n}";
    if n > 1 then
      h.S := lambda() => s + "x";
      yield return h.S().Length;
    end if;
    h.S := lambda() => "";
    yield return s.Length;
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
