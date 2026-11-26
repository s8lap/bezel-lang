//! case: s27_6_9908
//! doc: spec
//! section: 27.6
//! title: a method reference over a nullable narrowed by early exit,
//!   initializer or `and` captures a copy
//! rule: the instance is captured at formation — by reference for class- or
//!   interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.4
//! expect: run
//! output: 3
//!   -1
//!   7
//!   4
//!   -2
//!   -2
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a4_early_exit_and_init). Trace: Early(Pt(1, 2)) = 3; Early(null) = -1; Init
//!   copies Pt(3, 4), 7; ChoiceAnd(Named("abcd")) narrows and Size = 4; Circle(0)
//!   has Size 0, the `and` fails, -2; null, -2.
module Conf;

import System;

public record Pt(X: int, Y: int)
  public method Sum(): int => X + Y;
end Pt;

public choice Shape
  Circle(r: int),
  Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  private static method Early(o: Pt?): () -> int
    if o = null then return lambda() => -1; end;
    var f: () -> int := o.Sum;
    return f;
  end Early;

  private static method Init(): () -> int
    var o: Pt? := new Pt(3, 4);
    var f: () -> int := o.Sum;
    return f;
  end Init;

  private static method ChoiceAnd(o: Shape?): () -> int
    if o <> null and o.Size() > 0 then
      var f: () -> int := o.Size;
      return f;
    end;
    return lambda() => -2;
  end ChoiceAnd;

  public static method Main()
    Console.WriteLine(Early(new Pt(1, 2))());
    Console.WriteLine(Early(null)());
    Console.WriteLine(Init()());
    Console.WriteLine(ChoiceAnd(Shape.Named("abcd"))());
    Console.WriteLine(ChoiceAnd(Shape.Circle(0))());
    Console.WriteLine(ChoiceAnd(null)());
  end Main;
end Program;
