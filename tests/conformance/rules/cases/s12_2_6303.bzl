//! case: s12_2_6303
//! doc: spec
//! section: 12.2
//! title: a primary-constructor parameter takes no part in the blocked-name set
//! rule: A field generated to capture a primary-constructor parameter (§22.10) takes no part in this rule.
//! cites: 12.2, 22.10, 11.6
//! expect: run
//! stdout: x
//! notes: rvm-10921 probes/p18a_primary_ctor_param.bzl.
//!   `O`'s primary-constructor parameter `name` is not a member, and the nested base `N`'s `private` method `name` therefore blocks nothing; the program prints the parameter's value, "x".

module Conf;
public class O(name: string): O.N
  public class N
    private method name(): string => "n";
  end N;
  public method Get(): string => name;
end O;
public class Program
  public static method Main(): int
    using var o := new O("x");
    Console.WriteLine(o.Get());
    return 0;
  end Main;
end Program;
