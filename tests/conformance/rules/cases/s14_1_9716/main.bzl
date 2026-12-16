//! case: s14_1_9716
//! doc: spec
//! section: 14.1
//! title: a getter inherited from an imported B<X> read through this in DG<X> at X
//!   := string yields a string
//! rule: An **instantiation** of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 2.8
//! expect: run
//! output: 3
//!   3
//!   3
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   X_self_string_field (cross-module spelling)).
module App;
import Lib;
// trace: B comes from Lib; DG<string> derives Lib.B<string>; PD at T := string has type string; each iteration prints 3.
public class DG<X>: Lib.B<X>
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
