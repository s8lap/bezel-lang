//! case: s17_13_9784
//! doc: spec
//! section: 17.13
//! title: discarded nullable function-typed and string locals are still readable afterwards
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9, 7.8
//! expect: run
//! stdout: 20790
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe p3_captured_nullable_return, Nul).
//!   Nul discards a function-typed local of nullable type and a string? local, then reads both:
//!   f!(1) = 1 + k and s!.Length = 1 + digits(k). Summed over k in 0..199: 20100 + 690 = 20790.
//!   Leak-only on base.
module Conf;

public class Program

  public static method Mk(k: int): (int) -> int => lambda(x: int) => x + k;

  public static method Nul(k: int): int
    var f: ((int) -> int)? := Program.Mk(k);
    _ := f;
    var s: string? := "n" + k.ToString();
    _ := s;
    return f!(1) + s!.Length;
  end Nul;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Nul(i);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
