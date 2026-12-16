//! case: s9_4_9718
//! doc: spec
//! section: 9.4
//! title: a member call on a by-value parameter of an imported record type reads the
//!   receiver's string field
//! rule: `this` binds a **borrow of the receiver value**.
//! cites: 9.4, 28.3, 2.8
//! expect: run
//! output: 4
//!   4
//!   4
//! issue: 10730
//! notes: Harvested from the r47 rev-m21 review and the m21 producer's candidates
//!   (#10730, probe x1). Multi-module: lib.bzl declares the record, main.bzl
//!   imports it; the verdict is the same-module one (the rule makes no module
//!   distinction).
module App;
import Lib;
// trace: Rec comes from Lib; this.T is r022 / r122 / r222, each of length 4; Len returns the length, so the three lines are 4.
public class Program
  static method Take(e: Rec): int
    return e.Len();
  end Take;
  public static method Main()
    for var i in 0 ..< 3 do
      var r := new Rec(i, $"r{i}22");
      Console.WriteLine(Take(r));
    end for;
  end Main;
end Program;
