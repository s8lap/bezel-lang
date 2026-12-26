//! case: s7_5_7803
//! doc: spec
//! section: 7.5
//! title: a null-conditional call with a value result as a statement draws the discard warning
//! rule: The declared type of the chain's last segment decides, with the receiver's type
//!   arguments in place. A type `T` gives `T?`, a type that is already nullable stays as it is,
//!   and `()` stays `()`.
//! cites: 7.5, 21.9
//! expect: warn
//! diagnostic: discarded
//! issue: 11380
module Conf;

public class User
  public method Log(m: string)
    Console.WriteLine(m);
  end Log;

  public method Count(): int => 3;
end User;

public class Program
  public static method Main()
    using var a := new User();
    var u: User? := a;
    u?.Count();
  end Main;
end Program;
