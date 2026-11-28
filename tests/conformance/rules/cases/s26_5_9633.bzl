//! case: s26_5_9633
//! doc: spec
//! section: 26.5
//! title: a user extension on Range<int> that takes an argument still resolves
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 26.4
//! expect: run
//! stdout: 3
//! issue: 9605
//! notes: Harvested from the #9605 review (r43-rev-c216-9605, probe d.bzl: an over-rejection control). Bump is
//!   not an instance member of Range<int>, so 26.5 rule 2 finds it in the extension block on the
//!   receiver's type; the argument is meant for a user member, not a built-in property. Trace: 2 + 1
//!   prints 3.
module Conf;

extension Range<int>
  public method Bump(x: int): int
    return x + 1;
  end Bump;
end extension;

public class Program
  public static method Main()
    var r := 1..10;
    Console.WriteLine(r.Bump(2));
  end Main;
end Program;
