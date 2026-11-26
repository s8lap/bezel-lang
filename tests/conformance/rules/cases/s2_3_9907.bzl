//! case: s2_3_9907
//! doc: spec
//! section: 2.3
//! title: a user static class named Environment keeps its own members
//! rule: every other always-available name may be shadowed by local declarations under the
//!   normal
//! cites: 2.3, 26.5
//! expect: run
//! output: 42
//!   7
//! issue: 9385
module Conf;

public static class Environment
  public static method Foo(): int
    return 42;
  end Foo;
  public static property Bar: int => 7;
end Environment;

public class Program
  public static method Main()
    Console.WriteLine(Environment.Foo());
    Console.WriteLine(Environment.Bar);
  end Main;
end Program;
