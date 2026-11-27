//! case: s28_3_5_9828
//! doc: spec
//! section: 28.3.5
//! title: a bare-type-parameter call result at value and runtime-managed substitutions is no
//!   borrow
//! rule: at value/runtime-managed substitutions no borrow
//! cites: 28.3.5, 28.8, 28.9, 3.6
//! expect: run
//! stdout: 5 s 3
//! notes: Harvested from the #9683/#9684 review (r43-rev-c167-9683, probes2/probes3).
//!   Base-green control for the row-5 rejects s28_3_5_9822..9826: the same `Get(): T`
//!   shape at int, string, a record and a choice returns a plain value, so the `owned`
//!   parameter takes it (the marker is erased at a value substitution, 28.1). Trace:
//!   prints 5, s and 1 + 2.
module Conf;
import System;

public record Rec(a: int, b: int);

public choice Ch
  A,
  B(x: int);
end Ch;

public class PBox<T>
  private v: T;

  public constructor(v: T)
    this.v := v;
  end constructor;

  public method Get(): T => v;
end PBox;

public class Eater<T>
  public static method Take(owned x: T)
  end Take;
end Eater;

public class Program
  public static method Main(): int
    var bi := new PBox<int>(5);
    var bs := new PBox<string>("s");
    var br := new PBox<Rec>(new Rec(1, 2));
    var bc := new PBox<Ch>(Ch.A);
    Eater<int>.Take(bi.Get());
    Eater<string>.Take(bs.Get());
    Eater<Rec>.Take(br.Get());
    Eater<Ch>.Take(bc.Get());
    Console.WriteLine($"{bi.Get()} {bs.Get()} {br.Get().a + br.Get().b}");
    return 0;
  end Main;
end Program;
