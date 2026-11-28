//! case: s27_5_9879
//! doc: spec
//! section: 27.5
//! title: a string captured by an argument lambda declared in a loop with continue stays readable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 1400
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r15_arg_lambda_decl_in_loop). n
//!   = j mod 2; s = "q" + (n + k) has 2 characters. Per k, the inner loop adds Apply(2 + i) for
//!   i in 0 ..< n; k = 1 skips the field store by continue; the other k add h.F() = 2. n = 0:
//!   k=0 adds 2, k=1 adds 0, k=2 adds 2 = 4. n = 1: k=0 adds 2 + 2, k=1 adds 2, k=2 adds 2 + 2
//!   = 10. 100*4 + 100*10 = 1400.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Apply(f: () -> int): int
    return f();
  end Apply;

  public static method Use(n: int): () -> int
    var h := new Holder();
    var acc := 0;
    for var k in 0 ..< 3 do
      var s := "q" + (n + k).ToString();
      for var i in 0 ..< n do
        acc := acc + Apply(lambda() => s.Length + i);
      end for;
      if k = 1 then continue; end if;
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
