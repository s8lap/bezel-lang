//! case: s6_6_9753
//! doc: spec
//! section: 6.6
//! title: an outer nullable function local assigned, tested and reset with ??= inside an inner loop
//! rule: `x ??= e` assigns `e` only when `x`'s current value is null, with the typing and ownership
//!   rules of [§7.7](#sec-null-coalescing-and-=).
//! cites: 6.6, 7.7
//! expect: run
//! stdout: 4400
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var g: (() -> int)? := null;
      for var j in 0 ..< 5 do
        g := lambda() => 2;
        acc := acc + g!();
        g ??= lambda() => 9;
        if j = 3 then
          g := null;
        end if;
        g ??= lambda() => 4;
        acc := acc + g!();
      end for;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
