//! case: s7_5_9880
//! doc: spec
//! section: 7.5
//! title: ?. on a null TextReader? receiver skips ReadLine and ReadToEnd and answers null at every use
//! rule: if it is null the access does not occur and nothing to its right in the chain is evaluated
//! cites: 7.5, 7.8, stdlib 7.4
//! expect: run
//! output: none
//!   x
//!   none
//!   none
//!   none
//! notes: Harvested from the #9812 review (r43-rev-c247-9812, probe q1_null_loop, null-receiver half
//!   only). The non-null Console.In half is left out: it depends on the runner's standard input and
//!   Console.In as a value is still degraded (#2434). Every use position (local, `??` default, field
//!   store, callee return, ReadToEnd) must answer null for a null receiver.
module Conf;
import System.IO;

public class H
  public line: string? := null;
end H;

public class Program
  public static method Ret(r: TextReader?): string?
    return r?.ReadLine();
  end Ret;

  public static method Main(): int
    var nr: TextReader? := null;
    var h := new H();
    var a: string? := nr?.ReadLine();
    var b: string := nr?.ReadLine() ?? "x";
    h.line := nr?.ReadLine();
    var d: string? := Ret(nr);
    var f: string? := nr?.ReadToEnd();
    Console.WriteLine(a ?? "none");
    Console.WriteLine(b);
    Console.WriteLine(h.line ?? "none");
    Console.WriteLine(d ?? "none");
    Console.WriteLine(f ?? "none");
    return 0;
  end Main;
end Program;
