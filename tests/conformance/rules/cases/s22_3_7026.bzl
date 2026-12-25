//! case: s22_3_7026
//! doc: spec
//! section: 22.3
//! title: a `ref` argument naming a narrowed nullable local is admitted where the referent is int?
//! rule: A `ref` or `out` argument that is a bare local or parameter (`ref a`, `out a`)
//!   names that variable's storage, so its static type at the `ref`/`out` position
//!   (for this rule and for §14.5's exact unification alike) is the variable's
//!   declared type. ... over `n: int?` narrowed non-null, `ref n` matches
//!   `ref x: int?` and not `ref x: int`.
//! cites: 22.3, 7.4
//! expect: run
//! output: 1
//! notes: The accepting twin of s22_3_7025: the same narrowed nullable local,
//!   passed at a `ref x: int?` parameter, where the declared type matches the
//!   referent type.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int?) => 1;
    var n: int? := 3;
    if n <> null then
      Console.WriteLine(g(ref n).ToString());
    end;
    return 0;
  end Main;
end Program;
