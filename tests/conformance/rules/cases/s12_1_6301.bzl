//! case: s12_1_6301
//! doc: spec
//! section: 12.1
//! title: a private virtual member is overridden in the class the base class is nested in
//! rule: a `private` virtual member can be overridden only where §11.6 makes it visible, as in a derived class nested in the base class, and an `internal` one only in the base's module.
//! cites: 12.1, 11.6
//! expect: run
//! stdout: 2
//! notes: rvm-10921 probes/p02_private_override.bzl.
//!   `O` derives from `O.N` and `N` is nested in `O`, so §11.6 makes `N`'s `private` members visible in `O`; the `private override` of `F` is an override target. The virtual dispatch reaches `O`'s override, so the first line is "2".

module Conf;
public class O: O.N
  public class N
    private virtual method F(): int => 1;
    public method Use(): int => this.F();
  end N;
  private override method F(): int => 2;
end O;
public class Program
  public static method Main(): int
    using var o := new O();
    Console.WriteLine(o.Use());
    return 0;
  end Main;
end Program;
