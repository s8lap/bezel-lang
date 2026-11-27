//! case: s17_13_9785
//! doc: spec
//! section: 17.13
//! title: a lambda body discarding the function-typed and string locals it captures still reads them
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 27.5, 28.9
//! expect: run
//! stdout: 20790
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe p3_captured_nullable_return, Cap).
//!   The block lambda g discards the captured f and s and then reads both; g is itself discarded
//!   and then called. g(1) = f(1) + s.Length = (1 + k) + (1 + digits(k)); summed over k in 0..199:
//!   20100 + 690 = 20790. Leak-only on base.
module Conf;

public class Program

  public static method Mk(k: int): (int) -> int => lambda(x: int) => x + k;

  public static method Cap(k: int): int
    var f := Program.Mk(k);
    var s := "c" + k.ToString();
    var g := lambda(x: int) => do
      _ := f;
      _ := s;
      return f(x) + s.Length;
    end;
    _ := g;
    return g(1);
  end Cap;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Cap(i);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
