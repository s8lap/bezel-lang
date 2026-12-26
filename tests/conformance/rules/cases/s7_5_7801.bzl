//! case: s7_5_7801
//! doc: spec
//! section: 7.5
//! title: a chain that ends in a procedure call has the unit type
//! rule: The declared type of the chain's last segment decides, with the receiver's type
//!   arguments in place. A type `T` gives `T?`, a type that is already nullable stays as it is,
//!   and `()` stays `()`.
//! cites: 7.5, 4.7
//! expect: run
//! output: ran
//!   True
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
    var r: () := u?.Log("ran");
    var none: User? := null;
    var s: () := none?.Log("not printed");
    Console.WriteLine(r = s);
  end Main;
end Program;
