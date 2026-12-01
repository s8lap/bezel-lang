//! case: s7_5_9975
//! doc: spec
//! section: 7.5
//! title: a ?. read of ParamName through a type parameter bound to ArgumentException
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 14.2, 31.4
//! expect: run
//! output: pname
//!   noparam
//! issue: 9999
//! notes: ArgumentException declares ParamName (stdlib 2.15). A type parameter bound to it carries
//!   that surface (14.2), so e?.ParamName reads the string for a present receiver and is null
//!   otherwise.
module Conf;
// trace: Arg(ae): e is non-null, the access reads ParamName "pname"
// trace: Arg(null): the access does not occur, ?? "noparam" selects noparam

public class Program
  static method Arg<T>(e: T?): string where T: ArgumentException
    return e?.ParamName ?? "noparam";
  end Arg;

  public static method Main()
    using var ae := new ArgumentException("bad", "pname");
    Console.WriteLine(Arg<ArgumentException>(ae));
    Console.WriteLine(Arg<ArgumentException>(null));
  end Main;
end Program;
