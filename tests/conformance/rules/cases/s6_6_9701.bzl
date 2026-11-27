//! case: s6_6_9701
//! doc: spec
//! section: 6.6
//! title: ??= over a non-null function local keeps its value and a null one takes the new value
//! rule: **`??=`** is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current value is
//!   null
//! cites: 6.6, 7.7, 28.9
//! expect: run
//! stdout: 1531
//! notes: Harvested from the #9621 review (r43-rev-c145-9621, probe
//!   p28_coalesce_kept_then_overwritten_twice). When i mod 3 = 0 g starts as the 1-lambda, so `g ??=
//!   lambda() => 2` assigns nothing and b takes the 1-lambda; otherwise g is null and takes the
//!   2-lambda. The second `??=` never assigns (g is non-null by then); g is then overwritten twice
//!   and the final 6-lambda is called every round: 200 * 6 = 1200. b is called at the top of rounds
//!   1..199 for the previous round: 67 rounds (i in 0, 3, .., 198) hold the 1-lambda and 132 hold the
//!   2-lambda, 67 + 264 = 331. Total 1531.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    var b: (() -> int)? := null;
    for var i in 0 ..< 200 do
      if b <> null then
        acc := acc + b!();
      end if;
      var g: (() -> int)? := null;
      if i mod 3 = 0 then
        g := lambda() => 1;
      end if;
      g ??= lambda() => 2;
      b := g;
      g ??= lambda() => 4;
      g := lambda() => 5;
      g := lambda() => 6;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
