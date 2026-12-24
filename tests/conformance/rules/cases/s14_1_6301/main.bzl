//! case: s14_1_6301
//! doc: spec
//! section: 14.1
//! title: an imported generic class is instantiated at the type arguments the call names
//! rule: An instantiation of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 2.5, 14.2
//! expect: run
//! stdout: 123
//! notes: r49-10019-rebase corpus-candidates/vxw_v_string_sort (lib.bzl is the
//!   dependency, main.bzl the importing module).
//!   `Box<string>` is instantiated from the imported module and its
//!   `CompareTo` orders the elements by the int, so the sort prints
//!   "123".

module Conf;
import vxw_v_string_sort_lib;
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
