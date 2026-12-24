//! case: s7_3_6301
//! doc: spec
//! section: 7.3
//! title: a nullable message at a base chain into the built-in Exception is refused
//! rule: Assigning `null` to a non-nullable target is a compile error.
//! cites: 7.3, 31.4, 12.8
//! expect: reject
//! diagnostic: is nullable but the target type is non-nullable
//! notes: r49-m72-7233 corpus-candidates/s7_3_6824.bzl, trimmed to the one
//!   ground the rule decides.
//!   The built-in `Exception`'s message parameter is non-nullable, so the
//!   nullable `m` at the `base(m)` chain is refused where it is bound.

module Conf;
public class MyEx: Exception
  public constructor(m: string?) base(m); end constructor;
end MyEx;
public class Program
  public static method Main()
    var s: string? := null;
    var ex := new MyEx(s);
  end Main;
end Program;
