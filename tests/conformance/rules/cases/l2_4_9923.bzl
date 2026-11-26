//! case: l2_4_9923
//! doc: stdlib
//! section: 2.4
//! title: an undeclared Environment member is rejected inside a lambda body too
//! rule: public static class Environment
//! cites: 2.4, 27.5
//! expect: reject
//! diagnostic: getenvironmentvariable
//! issue: 9385
module Conf;

public class Program
  public static method Main()
    const f := lambda() => Environment.GetEnvironmentVariable("HOME");
    Console.WriteLine(f() ?? "n");
  end Main;
end Program;
