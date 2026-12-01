//! case: s14_1_9315
//! doc: spec
//! section: 14.1
//! title: a subclass in another module reads fields of an imported class whose base is a closed generic
//! rule: The declaring class and all classes derived from it
//! cites: 14.1, 12.1, 13.4
//! expect: run
//! output: 102.5
//!   102.5
//!   102.5
//!   102.5
//! issue: 9977
//! notes: A base clause is an instantiation site (§14.1), and a `protected` member is visible to every
//!   derived class (§14.2 visibility table), so a derived class reads an inherited field of a closed
//!   generic base in its property accessors, methods, constructor, `this.` and `base.` forms, with
//!   the value the base declared. Lib7's LC: A<string> reads a_i (10) and a_d (2.5) in its own
//!   accessor and method, and the importing module's Sub: LC reads the same inherited protected
//!   fields (§2.8: cross-module derivation sees `protected`), so every line is 10 followed by 2.5.
//!   Harvested from the #9977 review (rev-m17m18, probe p7).
module App7;
import Lib7;

public class Sub: LC
  public constructor(t: string) base(t); end constructor;
  public property Q: string => a_i.ToString() + a_d.ToString();
end Sub;

public class Program
  public static method Main()
    using var s := new Sub("x");
    Console.WriteLine(s.P);
    Console.WriteLine(s.M());
    Console.WriteLine(s.Q);
    using var l := new LC("y");
    Console.WriteLine(l.P);
  end Main;
end Program;
