//! case: s14_1_9710
//! doc: spec
//! section: 14.1
//! title: an inherited getter of B<X> read through this in DG<X> at X := string
//!   yields a string
//! rule: An **instantiation** of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1
//! expect: run
//! output: 3
//!   3
//!   3
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   M_self_string_field_this).
module Conf;
// trace: DG<string> derives B<string>; the member PD: T instantiated at T := string has type string; this.PD is abc, I() returns it, Length is 3.
public class B<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public property PD: T
    get => do
      return _v;
    end;
  end PD;
end B;

public class DG<X>: B<X>
  public constructor(v: X) base(v); end constructor;
  public method I(): X => this.PD;
end DG;
public class Program
  public static method Main()
    for var i in 0 ..< 3 do
      using var d := new DG<string>("abc");
      Console.WriteLine(d.I().Length);
    end for;
  end Main;
end Program;
