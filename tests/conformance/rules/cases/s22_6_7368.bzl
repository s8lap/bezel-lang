//! case: s22_6_7368
//! doc: spec
//! section: 22.6
//! title: a narrowed int? argument runs the primary constructor; a null one runs the declared one
//! rule: a narrowed `d: Dog?` is exact at a `Dog` parameter and converts to an `Animal` or a `Dog?` one
//! cites: 22.6, 7.4, 9.1
//! expect: run
//! output: 7
//!   1000
//! notes: Harvested from rev-m54 (#10682, fix on r30-c1): the issue repro, both halves. The narrowing is
//!   by the declaration initializer (7.4); the null-initialised local is not narrowed.
module Conf;

public record R(X: int)
  public constructor(x: int?) this((x ?? 0) + 1000); end constructor;
end R;

public class Program
  public static method Main(): int
    var nn: int? := 7;
    var r := new R(nn);
    Console.WriteLine(r.X);
    var p: int? := null;
    var r2 := new R(p);
    Console.WriteLine(r2.X);
    return 0;
  end Main;
end Program;
