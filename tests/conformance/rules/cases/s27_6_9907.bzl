//! case: s27_6_9907
//! doc: spec
//! section: 27.6
//! title: interface and extension method references over a narrowed nullable
//!   record capture it by copy
//! rule: the instance is captured at formation — by reference for class- or
//!   interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.4
//! expect: run
//! output: 7
//!   6
//!   -1
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a5_interface_and_ext). Trace: Pt(3, 4).Total = 3 + 4 = 7; the extension
//!   Twice = X * 2 = 6; ViaExt(null) takes the lambda, -1.
module Conf;

import System;

public interface IS
  method Total(): int;
end IS;

public record Pt(X: int, Y: int): IS
  public method Total(): int => X + Y;
end Pt;

public extension Pt
  public method Twice(): int => this.X * 2;
end;

public class Program
  private static method ViaRec(o: Pt?): () -> int
    if o <> null then
      var f: () -> int := o.Total;
      return f;
    end;
    return lambda() => -1;
  end ViaRec;

  private static method ViaExt(o: Pt?): () -> int
    if o <> null then
      var f: () -> int := o.Twice;
      return f;
    end;
    return lambda() => -1;
  end ViaExt;

  public static method Main()
    Console.WriteLine(ViaRec(new Pt(3, 4))());
    Console.WriteLine(ViaExt(new Pt(3, 4))());
    Console.WriteLine(ViaExt(null)());
  end Main;
end Program;
