//! case: s17_8_9207
//! doc: spec
//! section: 17.8
//! title: x! over a property that borrows a stored string? is read at every consumer (control)
//! rule: The operator is purely a type-system assertion (with a runtime null check); it does not move, copy, or borrow beyond what reading `x` already does.
//! cites: 17.8, 7.8, 28.3, 28.9
//! expect: run
//! stdout: 2230
//! notes: Harvested from the #9871 review (r43-rev-c296-9874, probe q_prop; 100 iterations). Let L = 290, the
//!   sum over i in 0..99 of the length of the string built from i (one letter plus the digits of i: 10*2
//!   + 90*3). The operand h.PQ! is a string? holding a string of length n = 1 + digits(i) in every
//!   iteration (PQ is the stored _q = "Q"+i). x! is its non-null value, so the reads are Length (n),
//!   s.Length (n), Take (n), (+"x") (n+1), the y-suffixed interpolation (n+1), k.S.Length (n) and
//!   lst[0].Length (n): 7n+2 per iteration, 7L + 200 = 2230. A leak or double release is invisible to a
//!   corpus run: this row pins the accepted program and its printed value.
module Conf;

public class H
  private _q: string?;
  public constructor(n: int)
    _q := "Q" + n.ToString();
  end constructor;
  public method MintQ(i: int): string?
    return "M" + i.ToString();
  end MintQ;
  public method BorQ(): string? => _q;
  public property PQ: string? => _q;
  public method Fn(): (int) -> string? => lambda(k: int): string? => "F" + k.ToString();
end H;
public class Sink
  public S: string := "";
end Sink;

public class Program
  public static method Take(s: string): int => s.Length;
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var h := new H(i);
      acc := acc + h.PQ!.Length;
      var s := h.PQ!;
      acc := acc + s.Length + Take(h.PQ!) + (h.PQ! + "x").Length + $"{h.PQ!}y".Length;
      var k := new Sink();
      k.S := h.PQ!;
      acc := acc + k.S.Length;
      var lst: Array<string> := [];
      lst.Add(h.PQ!);
      acc := acc + lst[0].Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
