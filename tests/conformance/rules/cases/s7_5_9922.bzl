//! case: s7_5_9922
//! doc: spec
//! section: 7.5
//! title: `?.IsReadOnly` in an if, a nullable local and an interpolation is false or null by receiver
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 4.1, 18.5
//! expect: run
//! output: c writable
//!   n not false
//!   ok
//!   c=False n=null
//!   False
//!   True
//!   False
//! issue: 8614
module Conf;

public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: ICollection<int>? := a;
    var n: ICollection<int>? := null;
    if c?.IsReadOnly = false then Console.WriteLine("c writable"); end;
    if n?.IsReadOnly = false then Console.WriteLine("BAD n"); else Console.WriteLine("n not false"); end;
    if c?.IsReadOnly ?? true then Console.WriteLine("BAD"); else Console.WriteLine("ok"); end;
    Console.WriteLine($"c={c?.IsReadOnly} n={n?.IsReadOnly}");
    var x: bool? := c?.IsReadOnly;
    var y: bool? := n?.IsReadOnly;
    Console.WriteLine(x = null);
    Console.WriteLine(y = null);
    Console.WriteLine(x!);
  end Main;
end Program;
