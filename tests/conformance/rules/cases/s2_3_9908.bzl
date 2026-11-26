//! case: s2_3_9908
//! doc: spec
//! section: 2.3
//! title: a user generic class named Span keeps its own writable Length
//! rule: every other always-available name may be shadowed by local declarations under the
//!   normal name-resolution rules
//! cites: 2.3, 4.14, 23.1
//! expect: run
//! stdout: 5
//! issue: 9271
module Conf;

public class Span<T>
  public property Length: int := 1;
end Span;

public class Program
  public static method Main()
    using var s := new Span<int>();
    s.Length := 5;
    Console.WriteLine(s.Length);
  end Main;
end Program;
