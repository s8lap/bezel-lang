//! case: s14_1_9715
//! doc: spec
//! section: 14.1
//! title: a getter of a generic class read through a typed receiver yields the
//!   substituted type
//! rule: An **instantiation** of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1
//! expect: run
//! output: 3
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   ctl_10664_typed_receiver (admitting twin of the self cases)).
module Conf;
// trace: B<string>.PD has type string by substitution; its value is abc, Length 3.
public class B<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public property PD: T
    get => do
      return _v;
    end;
  end PD;
end B;

public class Program
  public static method Main()
    using var d := new B<string>("abc");
    Console.WriteLine(d.PD.Length);
  end Main;
end Program;
