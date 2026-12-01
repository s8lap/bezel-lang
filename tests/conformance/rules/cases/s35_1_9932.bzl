//! case: s35_1_9932
//! doc: spec
//! section: 35.1
//! title: a choice payload admits the owned marker and a field named scoped
//! rule: CaseField       ::= "owned"? Identifier ":" Type SerializedClause? EqualityClause?
//! cites: 35.1, A.3, B.2
//! expect: run
//! output: 4
//!   7
//! issue: 10015
//! notes: Accepting twin of s35_1_9930 and s35_1_9931 (harvested from the #10015 review, rev-c22 probe
//!   accept_scoped_and_owned_names_A3). `owned d: D` uses the one marker the grammar admits, and
//!   `scoped` as a payload field name is an Identifier (contextual keyword, B.2). D has no destructor
//!   and no owned field, so the owned payload draws no disposal obligation of its own.
module Conf;
// trace: K.A(4) carries scoped = 4, so the case expression yields 4. K.B(d) carries D with V = 7,
// trace: so it yields d.V = 7

public class D
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
end D;

public choice K
  A(scoped: int),
  B(owned d: D),
  E;
end K;

public class Program
  static method Read(k: K): int
    return (case k of A(var s) => s, B(var d) => d.V, E => 0);
  end Read;

  public static method Main()
    var a := K.A(4);
    Console.WriteLine(Read(a));
    var b := K.B(new D(7));
    Console.WriteLine(Read(b));
  end Main;
end Program;
