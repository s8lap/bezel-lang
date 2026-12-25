//! case: s26_5_6603
//! doc: spec
//! section: 26.5
//! title: a property read that names no member of the receiver's type is a compile error at the name
//! rule: Where neither rule 1 nor this search supplies the name,
//!   nothing supplies it: the access names no member and is a
//!   compile error at the name, the diagnostic naming the
//!   receiver's static type ... The outcome is the same for every
//!   member access on a value, not only a call — a property or
//!   field read or write, and a method reference, which resolves
//!   its member exactly as the call does
//! cites: 26.5, 8.1
//! expect: reject
//! diagnostic: no member
module Conf;
// trace: The outcome is the same for a property read: Stopwatch declares no member of that name, so the read names no member and is a compile error at the name.
import System.Diagnostics;

public class Program
  public static method Main()
    var sw := Stopwatch.StartNew();
    var e: int := sw.TotallyBogusMember;
  end Main;
end Program;
