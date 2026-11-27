//! case: s6_6_9751
//! doc: spec
//! section: 6.6
//! title: a null-initialised nullable function local assigned by ??= and := is captured and reassigned
//! rule: `x ??= e` assigns `e` only when `x`'s current value is null, with the typing and ownership
//!   rules of [§7.7](#sec-null-coalescing-and-=).
//! cites: 6.6, 7.7, 27.5
//! expect: run
//! stdout: 4800
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var g: (() -> int)? := null;
      g ??= lambda() => 2;
      var h := lambda() => g!() + 1;
      acc := acc + h();
      g := lambda() => 3;
      acc := acc + h() + g!();
      var k := lambda() => g!() + 10;
      g := lambda() => 4;
      acc := acc + k();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
