//! case: s7_5_9952
//! doc: spec
//! section: 7.5
//! title: a chain of two null-conditional method references joined by ?? falls through to the static fallback
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 20632
//! notes: Harvested from the #9602 review (r43-rev-c125-9602, iso3/g2_chain3). `n1?.M ?? n2?.M ?? G` picks
//!   the first non-null operand (7.7, right-associative). n1 is non-null for even i, n2 for i divisible by
//!   3. Even i (100 values): i + 5, total 10400. Odd i divisible by 3 (3, 9, .. 195; 33 values, sum 3267):
//!   n2's M, i + 5, total 3267 + 165 = 3432. The remaining odd i fall to G, i + 1: all odd i give 10100,
//!   less the 33 above (3267 + 33 = 3300) is 6800. Total 10400 + 3432 + 6800 = 20632.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
end Hx;

public class Program
  static method G(i: int): int => i + 1;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      using var h2 := new Hx();
      var n1: Hx? := null;
      var n2: Hx? := null;
      if i mod 2 = 0 then n1 := h; end if;
      if i mod 3 = 0 then n2 := h2; end if;
      var g := n1?.M ?? n2?.M ?? Program.G;
      sum := sum + g(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
