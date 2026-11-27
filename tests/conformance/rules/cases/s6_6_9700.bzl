//! case: s6_6_9700
//! doc: spec
//! section: 6.6
//! title: a function value assigned by ??= into a null local and copied outward stays callable
//! rule: **`??=`** is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current value is
//!   null
//! cites: 6.6, 7.7, 28.9
//! expect: run
//! stdout: 1097
//! notes: Harvested from the #9621 review (r43-rev-c145-9621, probe p11_coalesce_into_null_then_kept). g
//!   is null, so `g ??= lambda() => 3` assigns the 3-lambda (the left side is null); b takes that
//!   value. On even i the iteration continues; on odd i g is overwritten and 5 is added. b's 3-lambda
//!   is called at the top of every round after the first: 199 * 3 = 597, plus 100 odd rounds * 5 =
//!   500, total 1097.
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
      g ??= lambda() => 3;
      b := g;
      if i mod 2 = 0 then
        continue;
      end if;
      g := lambda() => 5;
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
