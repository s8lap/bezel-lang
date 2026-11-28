//! case: s27_5_9892
//! doc: spec
//! section: 27.5
//! title: a string captured in a while loop with continue and break stays readable by the returned closure
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 2300
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r13_while_continue). n = j mod 4
//!   (fifty times each); s has 3 characters. The loop increments k first; k = n continues, k =
//!   3 breaks, otherwise it adds 3 + k. n = 0: k=1 adds 4, k=2 adds 5, k=3 breaks: x = 9,
//!   result 12. n = 1: k=1 continues, k=2 adds 5, break: result 8. n = 2: k=1 adds 4, k=2
//!   continues, break: result 7. n = 3: k=1 adds 4, k=2 adds 5, k=3 continues (the k = n test
//!   comes first), k=4 adds 7: x = 16, result 19. 50*(12 + 8 + 7 + 19) = 2300.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := "ab" + n.ToString();
    var x := 0;
    var k := 0;
    while k < 4 do
      k := k + 1;
      if k = n then continue; end if;
      if k = 3 then break; end if;
      var w := lambda() => s.Length + k;
      x := x + w();
    end while;
    return lambda() => x + s.Length;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
