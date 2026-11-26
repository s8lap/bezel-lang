//! case: s27_7_1_9902
//! doc: spec
//! section: 27.7.1
//! title: static method references to one method compare equal and a lambda
//!   never equals one, 200 times
//! rule: A lambda never equals a method reference
//! cites: 27.7.1
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9386 review (r43-rev-m206-9386, probe
//!   p03_short_circuit). Per iteration: `(P = g) or (P = P)` is true via the
//!   right operand (+1); `(P = Q) and (P = P)` is false; `(P <> Q) and (Q = Q)`
//!   is true (+1); `while P = g and n < 2` never runs; `while P <> g and n < 2`
//!   runs twice (+2); 4 * 200 = 800. The leak side of the review is not
//!   observable here.
module Conf;

import System;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;

  public static method Main(): int
    var t := 0;
    var g := lambda(x: int) => x;
    for var i in 0 ..< 200 do
      if (P = g) or (P = P) then t := t + 1; end if;
      if (P = Q) and (P = P) then t := t + 100; end if;
      if (P <> Q) and (Q = Q) then t := t + 1; end if;
      var n := 0;
      while P = g and n < 2 do n := n + 1; end while;
      while P <> g and n < 2 do n := n + 1; end while;
      t := t + n;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
