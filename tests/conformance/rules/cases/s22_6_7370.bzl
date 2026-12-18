//! case: s22_6_7370
//! doc: spec
//! section: 22.6
//! title: a string? local holding null is not narrowed, so a record's declared string? constructor runs
//! rule: **The argument's static type** is its type at the call
//! cites: 22.6, 7.4
//! expect: run
//! stdout: none!
//! notes: Harvested from rev-m54 (#10682): the string twin of the null-int? case; the declared constructor
//!   is the only candidate the null-initialised local reaches.
module Conf;

public record R(S: string)
  public constructor(s: string?) this((s ?? "none") + "!"); end constructor;
end R;

public class Program
  public static method Main(): int
    var n: string? := null;
    var r := new R(n);
    Console.WriteLine(r.S);
    return 0;
  end Main;
end Program;
