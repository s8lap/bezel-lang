//! case: s22_5_6302
//! doc: spec
//! section: 22.5
//! title: an imported primary constructor's required parameter is not bound by the empty list
//! rule: Every parameter that declares no default must be bound, positionally or by name
//! cites: 22.5, 22.10, 2.8.2
//! expect: reject
//! diagnostic: required parameter `s` is not supplied
//! notes: rvm-11375 probes/A01_req_string (lib.bzl is the dependency, main.bzl
//!   the importing module).
//!   The imported `Q` declares a primary constructor with the required
//!   parameter `s`; the empty argument list binds no parameter, so the
//!   call is refused where the constructor's parameters are bound.

module Conf;
import System;
import OLib;
public class Program
  public static method Main(): int
    Console.WriteLine(new Q().S());
    return 0;
  end Main;
end Program;
