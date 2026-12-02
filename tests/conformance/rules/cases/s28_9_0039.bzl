//! case: s28_9_0039
//! doc: spec
//! section: 28.9
//! title: an Fn? local assigned in a loop and returned from inside the loop stays callable
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3
//! expect: run
//! output: 20100
//! notes: Harvested from rev-c49 (#10118): base-green control (early return inside a loop after repeated overwrites).
module Conf;
// trace: In Early(hb, 2), g := h.cb on j = 0, 1, 2; at j = 2 the loop returns g!() = i + 1. Sum over i = 0..199 = 20100.
type Fn := () -> int;

public class H
  public cb: Fn;

  public constructor(k: int)
    this.cb := lambda() => k + 1;
  end constructor;
end H;

public class Program
  static method Early(h: H, c: int): int
    var g: Fn? := null;
    for var j in 0 ..< 5 do
      g := h.cb;
      if j = c then
        return g!();
      end if;
    end for;
    return 0;
  end Early;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var hb := new H(i);
      t := t + Early(hb, 2);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
