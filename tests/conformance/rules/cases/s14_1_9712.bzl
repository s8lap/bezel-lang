//! case: s14_1_9712
//! doc: spec
//! section: 14.1
//! title: a getter inherited from B<int> by Mid<X> has type int, not Mid's own type
//!   argument
//! rule: An **instantiation** of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1
//! expect: run
//! output: 42
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   W2_base_at_int_derived_at_string).
module Conf;
// trace: Mid<string> derives B<int>, so PD: T instantiated at T := int has type int, whatever X is; the constructor passes 42 to the base; I() returns 42.
public class B<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public property PD: T
    get => do
      return _v;
    end;
  end PD;
end B;

public class Mid<X>: B<int>
  public constructor(v: X) base(42); end constructor;
  public method I(): int => this.PD;
end Mid;
public class Program
  public static method Main()
    using var d := new Mid<string>("abc");
    Console.WriteLine(d.I());
  end Main;
end Program;
