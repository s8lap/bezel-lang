//! case: s27_5_9533
//! doc: spec
//! section: 27.5
//! title: a closure local captured by a closure stored in a field survives a throw caught by the same method
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! stdout: 52900
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r08; use-after-free on the pre-fix base). x = (n+1)+7 after the call; n = 1 throws and the catch adds
//!   1000; the finally adds r() = n + 1; y = x + r(). n=0: 8+1+1 = 10; n=1: 9+1000+2+2 = 1013; n=2: 10+3+3 = 16; n=3: 11+4+4 = 19. Sum 1058, x 50 = 52900.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var h := new Holder();
    var x := 0;
    try
      h.F := lambda() => r() + 7;
      x := h.F();
      if n = 1 then
        throw new InvalidOperationException("boom");
      end if;
      h.F := lambda() => n;
    catch
      InvalidOperationException => do x := x + 1000; end,
    finally
      x := x + r();
    end try;
    var y := x + r();
    return lambda() => y;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
