//! case: s26_5_9632
//! doc: spec
//! section: 26.5
//! title: ThenByDescending on a Dictionary is rejected: no extension block on it declares one
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 26.5.1
//! expect: reject
//! diagnostic: ThenByDescending
//! issue: 9564
//! notes: Harvested from the #9564 review (r43-rev-c213-9564, probe q1.bzl, the Dictionary head).
//!   Dictionary<string, int> has no instance member ThenByDescending, and no extension block on it, its
//!   base types or its interfaces declares one; only `public extension IOrderedEnumerable<T>` does
//!   (stdlib 5). Twin: l5_9630.
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    var w := d.ThenByDescending(lambda(x) => 1);
    Console.WriteLine("compiled");
  end Main;
end Program;
