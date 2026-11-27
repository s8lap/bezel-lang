//! case: s6_6_9752
//! doc: spec
//! section: 6.6
//! title: a null-initialised nullable function local reassigned across an early return keeps the last value
//! rule: `x ??= e` assigns `e` only when `x`'s current value is null, with the typing and ownership
//!   rules of [§7.7](#sec-null-coalescing-and-=).
//! cites: 6.6, 7.7
//! expect: run
//! stdout: 1800
module Conf;

public class Program
  public static method Go(c: int): int
    var g: (() -> int)? := null;
    g ??= lambda() => 2;
    if c = 1 then
      return g!();
    end if;
    g := lambda() => 3;
    if c = 2 then
      return g!();
    end if;
    g := lambda() => 4;
    return g!();
  end Go;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      acc := acc + Program.Go(1) + Program.Go(2) + Program.Go(3);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
