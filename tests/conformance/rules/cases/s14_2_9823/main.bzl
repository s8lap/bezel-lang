//! case: s14_2_9823
//! doc: spec
//! section: 14.2
//! title: a getter read through a bound IHas<string> over an imported class yields a
//!   string
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless
//!   of which conformance category T belongs to
//! cites: 14.2, 2.8
//! expect: run
//! output: 3
//!   3
//!   3
//! issue: 10664
//! notes: Harvested from the r47 rev-m17 review (#10664, narrow #10602; probe
//!   X_bound_string_field (cross-module spelling)).
module App;
import Lib;
// trace: the interface and the class come from Lib; E: Lib.IHas<string> exposes P: string, the same as in one module; each iteration prints 3.
public class Program
  static method ViaB<E>(e: E): int where E: Lib.IHas<string>
    var r := e.P;
    return r.Length;
  end ViaB;
  public static method Main()
    for var i in 0 ..< 3 do
      using var d := new Lib.CS("abc");
      Console.WriteLine(Program.ViaB(d));
    end for;
  end Main;
end Program;
