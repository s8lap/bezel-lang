//! case: s7_5_7802
//! doc: spec
//! section: 7.5
//! title: a null-conditional procedure call as a statement draws no discard warning
//! rule: So `user?.Log("Accessed");` has the type `()` whether or not the call runs, and draws
//!   no discard warning
//! cites: 7.5, 21.9
//! expect: quiet
//! issue: 11380
module Conf;

public class User
  public method Log(m: string)
    Console.WriteLine(m);
  end Log;

  public method Count(): int => 3;
end User;

public class Door
  public static method Open(u: User?)
    u?.Log("Accessed");
  end Open;
end Door;
