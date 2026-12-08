//! case: s27_5_5604
//! doc: spec
//! section: 27.5
//! title: a nullable captured function local assigned by ??= after capture is
//!   visible to the lambda
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 6.6, 28.9
//! expect: run
//! output: 41200
//! issue: 9543
//! notes: h reads the captured g at call time. g ??= lambda() => 3 + i assigns the
//!   null g. h() = (3+i)+1; g!() = 3+i. Per i: 2i + 7; sum 41200.
module Conf;
import System;
public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var g: (() -> int)? := null;
      var h := lambda() => g!() + 1;
      g ??= lambda() => 3 + i;
      acc := acc + h() + g!();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
