//! case: s9_4_9719
//! doc: spec
//! section: 9.4
//! title: a generic callee bound to an imported record calls a member reading the
//!   receiver's string field
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3, 2.8, 14.2
//! expect: run
//! output: 3
//!   3
//!   3
//! issue: 10730
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10730, probe x6). Multi-module: lib.bzl declares the record, main.bzl
//!   imports it; the verdict is the same-module one (the rule makes no module
//!   distinction).
module App;
import Lib;
// trace: Rec implements IA from Lib; Get("x") returns "x" + this.T, i.e. xr0 / xr1 / xr2, each of length 3.
public class Program
  static method TakeG<T>(e: T): int where T: IA
    return e.Get("x").Length;
  end TakeG;
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"r{i}");
      Console.WriteLine(TakeG<Rec>(r));
    end for;
  end Main;
end Program;
