//! case: s27_6_1410
//! doc: spec
//! section: 27.6
//! title: int.TryParse is formed at (string, out int) -> bool
//! rule: `int.TryParse` forms `(string, out int) -> bool`, and a call through the value hands the callee the caller's location
//! cites: 27.6, 27.1, 22.3
//! expect: run
//! stdout: 42
//!   False
//! issue: 10688
module Conf;

public class Program
  public static method Main()
    var f: (string, out int) -> bool := int.TryParse;
    if f("42", out var n) then Console.WriteLine(n); end if;
    Console.WriteLine(f("x", out var m));
  end Main;
end Program;
