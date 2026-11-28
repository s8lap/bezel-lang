//! case: s28_3_6_9712
//! doc: spec
//! section: 28.3.6
//! title: a plain IEnumerable parameter returned from an instance method under an unmarked return is
//!   rejected
//! rule: Returning a **borrow** — a bare field or property read, a plain parameter, a captured binding —
//!   is a compile error
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe r02). `Pass(seq) => seq` returns a
//!   plain parameter through an unmarked mint-announcing head; before the fix the program compiled
//!   and read freed memory (heap-use-after-free on the base). Admitting twin: s28_3_6_9717 (a fresh
//!   query over the parameter).
module Conf;

public class H
  public method Pass(seq: IEnumerable<int>): IEnumerable<int> => seq;
end H;

public class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      using var h := new H();
      var xs: Array<int> := [3, 1, 4];
      var q := xs.Where(lambda(x) => x > 1);
      if h.Pass(q).Count() <> 2 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
