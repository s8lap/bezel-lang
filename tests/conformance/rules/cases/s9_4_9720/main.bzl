//! case: s9_4_9720
//! doc: spec
//! section: 9.4
//! title: an imported callee taking an imported record by value calls a member
//!   reading its string field
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3, 2.8
//! expect: run
//! output: 4
//!   4
//!   4
//! issue: 10730
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10730, probe x3 (admitting control)). Multi-module: lib.bzl declares the
//!   record, main.bzl imports it; the verdict is the same-module one (the rule
//!   makes no module distinction).
module App;
import Lib;
// trace: Util.Take and Rec are both from Lib; Len returns the string length of r022 / r122 / r222, which is 4.
public class Program
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"r{i}22");
      Console.WriteLine(Util.Take(r));
    end for;
  end Main;
end Program;
