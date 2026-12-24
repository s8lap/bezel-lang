//! case: s12_2_6301
//! doc: spec
//! section: 12.2
//! title: a private base member does not block a declaration outside the nesting
//! rule: a `private` base member blocks exactly where §11.6 makes it visible at the derived declaration site, which is in a derived class nested in the base class and in a derived class that the base class is nested in, at any depth. Everywhere else it never blocks
//! cites: 12.2, 11.6
//! expect: run
//! stdout: 1
//! notes: rvm-10921 probes/p04_unrelated_base.bzl.
//!   `Base` is neither nested in `Derived` nor encloses it, so §11.6 does not make `Base`'s `private` member `F` visible at the derived declaration site and it blocks nothing; `Derived`'s own `F` is a distinct member. `d.Use()` reaches the base's `F`, so the first line is "1".

module Conf;
public class Base
  private method F(): int => 1;
  public method Use(): int => this.F();
end Base;
public class Derived: Base
  public method F(): int => 2;
end Derived;
public class Program
  public static method Main(): int
    using var d := new Derived();
    Console.WriteLine(d.Use());
    Console.WriteLine(d.F());
    return 0;
  end Main;
end Program;
