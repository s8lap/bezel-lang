//! case: s2_8_2_8601
//! doc: spec
//! section: 2.8.2
//! title: an external instantiation of a class-bound generic reads the bound's type
//! rule: An external instantiation behaves identically to a same-module
//!   instantiation of the same generic at the same arguments.
//! cites: 2.8.2, 14.2, 12
//! expect: run
//! output: abc
//! notes: r49-10907 corpus-candidates/x_pb_ret.app.bzl and x_pb_ret.lib.bzl —
//!   the #10878 lane at a module boundary: `G.L` is declared in the imported
//!   module, and the call in the importing module instantiates it at `D`,
//!   a descendant of `Base<string>`; the member read through the bound has the
//!   bound's type argument, exactly as a same-module instantiation does.
module App;
import Lib;
public class Program
  public static method Main(): int
    using var x := new D("abc");
    Console.WriteLine(G.L(x));
    return 0;
  end Main;
end Program;
