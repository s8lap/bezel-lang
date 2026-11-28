//! case: s27_5_9999
//! doc: spec
//! section: 27.5
//! title: a capturer stored before a throw keeps the captured local usable after the exception is caught
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9, 28.3
//! expect: run
//! output: 21100
//! notes: Harvested from the #9757 review (r43-rev-c245-9757, probe r10b_throw_capturer). w is stored
//!   every call; at n = 2 Inner throws after the store and Use returns 5. h.F() reads w, i.e. r()+100
//!   with r = n+1: n=0: Use=1, F=101 -> 102; n=1: 2 + 102 = 104; n=2: 5 + 103 = 108 (r is read after
//!   Inner exited by the exception); n=3: 4 + 104 = 108; cycle 422; 50*422 = 21100.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public G: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Inner(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    h.F := w;
    if n = 2 then
      throw new ArgumentException("x");
    end if;
    return r;
  end Inner;

  public static method Use(n: int, h: Holder): int
    try
      var f := Inner(n, h);
      return f();
    catch
      ArgumentException => do
        return 5;
      end
    end try;
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4, h) + h.F() + h.G();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
