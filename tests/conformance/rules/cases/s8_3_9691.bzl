//! case: s8_3_9691
//! doc: spec
//! section: 8.3
//! title: Equals on bound JsonSerializer locals is reference equality
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.3, 28.9
//! expect: run
//! output: True
//!   False
//!   True
//! issue: 9793
//! notes: Harvested from the #9793 review (r43-rev-c228-9793, probe p01_bound_local, JsonSerializer twin of
//!   s8_3_9670). A bound local argument is not a fresh temporary, so it must be compared and left alone:
//!   a is a, a is not the distinct b, and a's identity hash is stable.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var a := new JsonSerializer();
    using var b := new JsonSerializer();
    Console.WriteLine(a.Equals(a));
    Console.WriteLine(a.Equals(b));
    Console.WriteLine(a.GetHashCode() = a.GetHashCode());
  end Main;
end Program;
