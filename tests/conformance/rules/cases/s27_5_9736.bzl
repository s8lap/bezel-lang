//! case: s27_5_9736
//! doc: spec
//! section: 27.5
//! title: writes made before an exception escapes the maker are seen by the stored closures afterwards
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 162
//!   7
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe r23_exception_two_lambdas;
//!   calls are sequenced as statements and the final cell value is cccc so the paths differ).
module Conf;

public class Holder
  public a: () -> int := lambda() => 0;
  public b: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Make(h: Holder, n: int)
    var s := "a" + n.ToString();
    h.a := lambda() => s.Length;
    h.b := lambda() => do s := s + "x"; return s.Length; end;
    s := "bb" + n.ToString();
    if n mod 3 <> 1 then
      throw new InvalidOperationException("boom");
    end;
    s := "cccc";
  end Make;

  public static method Main(): int
    var total := 0;
    var caught := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      try
        Program.Make(h, i);
      catch
        InvalidOperationException => do caught += 1; end,
      end try;
      total += h.a();
      total += h.b();
      total += h.a();
      h.b := lambda() => 2;
      total += h.a();
    end for;
    Console.WriteLine(total);
    Console.WriteLine(caught);
    return 0;
  end Main;
end Program;
