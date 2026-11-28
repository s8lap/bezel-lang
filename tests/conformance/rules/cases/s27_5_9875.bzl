//! case: s27_5_9875
//! doc: spec
//! section: 27.5
//! title: a string captured in a loop body, with a conditional capture site, and read by a field closure
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 3000
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r4_decl_in_loop_cond_site). n =
//!   j mod 2; s = "q" + (n + k) has 2 characters for k in 0..3. Per k, when n + k is even the
//!   local closure adds 2 + k; every k then adds h.F() = 2. n = 0: k=0 adds 2 + 2, k=1 adds 2,
//!   k=2 adds 4 + 2, k=3 adds 2 = 14. n = 1: k=0 adds 2, k=1 adds 3 + 2, k=2 adds 2, k=3 adds 5
//!   + 2 = 16. 100*14 + 100*16 = 3000.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var h := new Holder();
    var acc := 0;
    for var k in 0 ..< 4 do
      var s := "q" + (n + k).ToString();
      if (n + k) mod 2 = 0 then
        var w := lambda() => s.Length + k;
        acc := acc + w();
      end if;
      h.F := lambda() => s.Length;
      acc := acc + h.F();
    end for;
    return lambda() => acc;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 2);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
