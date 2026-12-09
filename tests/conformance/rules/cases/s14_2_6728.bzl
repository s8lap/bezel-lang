//! case: s14_2_6728
//! doc: spec
//! section: 14.2
//! title: Math.Min at an explicit nullable primitive type argument is
//!   rejected
//! rule: a class or interface bound admits only non-nullable substitutions,
//!   as `where T: class` does
//! cites: 14.2, 14.5, 7.1
//! expect: reject
//! diagnostic: constraint
//! issue: 10471
//! notes: Harvested from the rev-m36 review (#10471). One error site; the
//!   accepting twin differs only at that site.
module Conf;
public class Program
  public static method Main(): int
    var r := Math.Min<int?>(1, 2);
    return 0;
  end Main;
end Program;
