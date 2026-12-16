//! case: s14_1_9713
//! doc: spec
//! section: 14.1
//! title: a getter inherited through a two-level generic chain has the innermost
//!   argument's type
//! rule: An **instantiation** of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1
//! expect: run
//! output: 42
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   W3_two_level_chain).
module Conf;
// trace: D2 derives D1<int>, which derives B<int>; PD at T := int has type int; I() returns 42.
public class B<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public property PD: T
    get => do
      return _v;
    end;
  end PD;
end B;

public class D1<X>: B<X>
  public constructor(v: X) base(v); end constructor;
end D1;
public class D2: D1<int>
  public constructor(v: int) base(v); end constructor;
  public method I(): int => this.PD;
end D2;
public class Program
  public static method Main()
    using var d := new D2(42);
    Console.WriteLine(d.I());
  end Main;
end Program;
