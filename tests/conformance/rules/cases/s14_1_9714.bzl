//! case: s14_1_9714
//! doc: spec
//! section: 14.1
//! title: a generic getter returning another getter of its class at the same type
//!   argument yields it
//! rule: An **instantiation** of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1
//! expect: run
//! output: 3
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   W4_getter_calls_generic_getter).
module Conf;
// trace: Aux: T and PD: T are both instantiated at T := string; PD returns Aux, which is abc; Length is 3.
public class B<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public property Aux: T => _v;
  public property PD: T
    get => do
      return Aux;
    end;
  end PD;
end B;
public class DG<X>: B<X>
  public constructor(v: X) base(v); end constructor;
  public method I(): X => this.PD;
end DG;
public class Program
  public static method Main()
    using var d := new DG<string>("abc");
    Console.WriteLine(d.I().Length);
  end Main;
end Program;
