//! case: s26_5_9631
//! doc: spec
//! section: 26.5
//! title: ThenBy on an Array is rejected: no extension block on its type or interfaces declares it
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 26.5.1
//! expect: reject
//! diagnostic: ThenBy
//! issue: 9564
//! notes: Harvested from the #9564 review (r43-rev-c213-9564, probe q1.bzl, the Array head; #9387 is the same
//!   defect). Array<int> and its base types and interfaces (IEnumerable<int>) have no extension block
//!   declaring ThenBy; only `public extension IOrderedEnumerable<T>` does (stdlib 5). Twin: l5_9630
//!   (ThenBy after OrderBy).
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3);
    var v := a.ThenBy(lambda(x) => x);
    Console.WriteLine("compiled");
  end Main;
end Program;
