//! case: s2_8_2_6302
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class's comparison reads its own member across the boundary
//! rule: Cross-module use of a public generic is not restricted relative to same-module use.
//! cites: 2.8.2, 14.1, 12.1
//! expect: run
//! stdout: 123
//! notes: r49-10019-rebase corpus-candidates/virtV_new_string (lib.bzl is the
//!   dependency, main.bzl the importing module).
//!   The imported `Box<string>`'s `CompareTo` reads the int through its own
//!   virtual member; cross-module use of a public generic is not restricted
//!   relative to same-module use, so the sort prints "123".

module Conf;
import virtV_new_string_lib;
public class Program
  public static method Main(): int
    using var a := new Box<string>("q", 3);
    using var b := new Box<string>("q", 1);
    using var c := new Box<string>("q", 2);
    var l := new Array<Box<string>>();
    l.Add(a);
    l.Add(b);
    l.Add(c);
    l.Sort();
    for var e in l do Console.Write(e.V.ToString()); end for;
    Console.WriteLine("");
    return 0;
  end Main;
end Program;
