//! case: s12_2_6302
//! doc: spec
//! section: 12.2
//! title: a private member of a sibling nested class blocks nothing
//! rule: a `private` base member blocks exactly where §11.6 makes it visible at the derived declaration site, which is in a derived class nested in the base class and in a derived class that the base class is nested in, at any depth. Everywhere else it never blocks
//! cites: 12.2, 11.6
//! expect: run
//! stdout: 1
//! notes: rvm-10921 probes/p05_sibling_nested.bzl.
//!   `O` derives from `Outer.A`, and `Outer` neither encloses `O` nor is enclosed by it, so §11.6's grant is lexical and does not reach `O`; `A`'s `private` member `F` blocks nothing. `o.Use()` reaches `A`'s `F`, so the first line is "1".

module Conf;
public class Outer
  public class A
    private method F(): int => 1;
    public method Use(): int => this.F();
  end A;
end Outer;
public class O: Outer.A
  public method F(): int => 2;
end O;
public class Program
  public static method Main(): int
    using var o := new O();
    Console.WriteLine(o.Use());
    Console.WriteLine(o.F());
    return 0;
  end Main;
end Program;
