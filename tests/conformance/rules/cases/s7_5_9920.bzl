//! case: s7_5_9920
//! doc: spec
//! section: 7.5
//! title: `?.IsReadOnly` on an ICollection<int>? call result evaluates the receiver once, first
//! rule: The receiver is evaluated first; if it is null the access does not occur and nothing
//!   to its right in the chain is evaluated
//! cites: 7.5, 4.1
//! expect: run
//! output: eval
//!   False
//!   evalnull
//!   True
//!   eval
//!   False
//! issue: 8614
module Conf;

public class Program
  public static method Get(a: Array<int>): ICollection<int>?
    Console.WriteLine("eval");
    return a;
  end Get;

  public static method GetNull(none: ICollection<int>?): ICollection<int>?
    Console.WriteLine("evalnull");
    return none;
  end GetNull;

  public static method Main()
    var a: Array<int> := [7, 8, 9];
    Console.WriteLine(Get(a)?.IsReadOnly ?? true);
    Console.WriteLine(GetNull(null)?.IsReadOnly ?? true);
    const r: bool? := Get(a)?.IsReadOnly;
    Console.WriteLine(r ?? true);
  end Main;
end Program;
