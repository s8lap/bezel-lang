//! case: s6_6_9754
//! doc: spec
//! section: 6.6
//! title: ??= and := of user-method and conditional function producers onto null-initialised locals
//! rule: `x ??= e` assigns `e` only when `x`'s current value is null, with the typing and ownership
//!   rules of [§7.7](#sec-null-coalescing-and-=).
//! cites: 6.6, 7.7
//! expect: run
//! stdout: 4000
module Conf;

public class Program
  public static method Make(k: int): () -> int
    return lambda() => k;
  end Make;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var g: (() -> int)? := null;
      g ??= Program.Make(2);
      acc := acc + g!();
      g := Program.Make(3);
      acc := acc + g!();
      var c := i mod 2 = 0;
      var h: (() -> int)? := null;
      h := (if c then lambda() => 10 else lambda() => 20);
      acc := acc + h!();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
