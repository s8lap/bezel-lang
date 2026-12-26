//! case: s39_3_6403
//! doc: spec
//! section: 39.3
//! title: a lambda that is invoked where it is written uses what the closure it calls captures
//! rule: its invocation after the kill is a use of the variable
//! cites: 39.3, 27.5
//! expect: reject
//! diagnostic: captures
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    var item := new R(1);
    var read := lambda(): int => item.N;
    item.Dispose();
    Console.WriteLine((lambda(): int => read())());
  end Main;
end Program;
