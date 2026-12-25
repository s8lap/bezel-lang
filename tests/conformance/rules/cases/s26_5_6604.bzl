//! case: s26_5_6604
//! doc: spec
//! section: 26.5
//! title: an access that names no member of a dictionary's type is a compile error at the name
//! rule: Where neither rule 1 nor this search supplies the name,
//!   nothing supplies it: the access names no member and is a
//!   compile error at the name, the diagnostic naming the
//!   receiver's static type
//! cites: 26.5, 4.8
//! expect: reject
//! diagnostic: no member
module Conf;
// trace: Dictionary<K, V> declares no member named TotallyBogusMember and no extension block over it declares one, so the access names no member: a compile error at the name.
import System.Collections.Generic;

public class Program
  public static method Main()
    using var d := new Dictionary<string, int>();
    d.TotallyBogusMember();
  end Main;
end Program;
