//! case: s7_5_9951
//! doc: spec
//! section: 7.5
//! title: a null-conditional method reference in one if-expression arm and a plain reference in the other
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 20
//! expect: run
//! stdout: 20700
//! notes: Harvested from the #9602 review (r43-rev-c125-9602, cond/h2_cond_arm_both). `hn` is non-null when i is
//!   even. By i mod 4: 0 takes `hn?.M` non-null, so i + 5 (sum of i = 4900 over i = 0, 4, .. 196, plus 250
//!   = 5150); 1 takes `hn?.M` null, so the fallback G, i + 1 (4950 + 50 = 5000); 2 and 3 take `h2.M`, so
//!   i + 5 (5000 + 250 = 5250 and 5050 + 250 = 5300). Total 20700.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
end Hx;

public class Program
  static method G(i: int): int => i + 1;

  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := Program.G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      using var h2 := new Hx();
      var hn: Hx? := null;
      if i mod 2 = 0 then hn := h; end if;
      var f: ((int) -> int)? := (if i mod 4 < 2 then hn?.M else h2.M);
      var g := f ?? dflt;
      sum := sum + g(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
