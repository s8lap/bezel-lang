//! case: s27_5_9673
//! doc: spec
//! section: 27.5
//! title: an async method's string local captured on a taken branch and released is read intact
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! stdout: 900
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe
//!   q04_async_string_taken_branch_overwrite). s is "a" followed by n, always two characters. For n > 1
//!   the field lambda returns s + "x" and a = its Length = 3. After the await (1) the field is
//!   overwritten. Result s.Length + a + 1 = 2 + a + 1: n = 0, 1 give 3; n = 2, 3 give 6. Per four passes
//!   18; times 50 = 900. Totals are the sum over j in 0..199 (50 passes of each n = j mod 4). Pins the
//!   observable half (stdout, no use-after-free or abort); leak bounds are residue and not asserted.
module Conf;
public class Holder
  public F: () -> int := lambda() => 0;
  public S: () -> string := lambda() => "";
end Holder;
public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;
  public static method Put(out g: () -> int, n: int)
    g := lambda() => n;
  end Put;
  public static async method Use(n: int, h: Holder): Task<int>
    var s := $"a{n}";
    var a := 0;
    if n > 1 then
      h.S := lambda() => s + "x";
      a := h.S().Length;
    end if;
    var t := await Tick();
    h.S := lambda() => "";
    return s.Length + a + t;
  end Use;
  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4, h).Result;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
