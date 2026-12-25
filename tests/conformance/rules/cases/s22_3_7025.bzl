//! case: s22_3_7025
//! doc: spec
//! section: 22.3
//! title: a `ref` argument naming a narrowed nullable local is rejected where the referent is int
//! rule: A `ref` or `out` argument that is a bare local or parameter (`ref a`, `out a`)
//!   names that variable's storage, so its static type at the `ref`/`out` position
//!   (for this rule and for §14.5's exact unification alike) is the variable's
//!   declared type. ... over `n: int?` narrowed non-null, `ref n` matches
//!   `ref x: int?` and not `ref x: int`.
//! cites: 22.3, 7.4
//! expect: reject
//! diagnostic: referent
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row r10). The bare variable
//!   names its declared location, so the declared `int?` is the argument's
//!   static type at the `ref` position and the flow narrowing does not make it
//!   an `int`. The accepting twin is s22_3_7026, the same local at a
//!   `ref x: int?` parameter.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int) => do x := x + 1; return x; end;
    var n: int? := 3;
    if n <> null then
      Console.WriteLine(g(ref n).ToString());
    end;
    return 0;
  end Main;
end Program;
