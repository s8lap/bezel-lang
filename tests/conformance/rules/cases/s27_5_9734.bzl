//! case: s27_5_9734
//! doc: spec
//! section: 27.5
//! title: two closures stored from an async body see the writes made across its awaits
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe r20_async_two_lambdas; Main is
//!   async here and the final addition is sequenced).
module Conf;

public class Holder
  public a: () -> int := lambda() => 0;
  public b: () -> int := lambda() => 0;
end Holder;

public class Program
  public static async method Work(h: Holder, n: int): Task<int>
    var s := "a" + n.ToString();
    h.a := lambda() => s.Length;
    await Task.Delay(0);
    h.b := lambda() => do s := s + "x"; return s.Length; end;
    s := "bbbb" + n.ToString();
    await Task.Delay(0);
    var bv := h.b();
    return bv + s.Length;
  end Work;

  public static async method Main(): Task<int>
    var total := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      total += await Program.Work(h, i);
      total += h.a();
      total += h.b();
      total += h.a();
      h.a := lambda() => 1;
      total += h.b();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
