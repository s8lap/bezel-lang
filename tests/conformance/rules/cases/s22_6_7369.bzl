//! case: s22_6_7369
//! doc: spec
//! section: 22.6
//! title: an int? parameter is never narrowed, so a record's declared int? constructor runs for it
//! rule: **The argument's static type** is its type at the call
//! cites: 22.6, 7.4
//! expect: run
//! output: 1007
//!   1000
//! notes: Harvested from rev-m54 (#10682): the parameter is read at its declared type, so the declared
//!   constructor is the exact candidate even when the caller passes 7.
module Conf;

public record R(X: int)
  public constructor(x: int?) this((x ?? 0) + 1000); end constructor;
end R;

public class Program
  public static method Main(): int
    var r := Build(7);
    Console.WriteLine(r.X);
    var r2 := Build(null);
    Console.WriteLine(r2.X);
    return 0;
  end Main;

  public static method Build(n: int?): R
    return new R(n);
  end Build;
end Program;
