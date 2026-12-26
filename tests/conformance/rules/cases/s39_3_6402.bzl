//! case: s39_3_6402
//! doc: spec
//! section: 39.3
//! title: a lambda that is only formed in the head of a case does not use what the closure it
//!   calls captured
//! rule: Passing a closure after the kill is a use of the variable where the parameter is call-
//!   bounded
//! cites: 39.3
//! expect: run
//! output: formed
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
end R;
public class Later(work: () -> int)
  public method Go(): int => work();
end Later;

public class Program
  public static method Main()
    var value := new R(7);
    var read := lambda() => value.Get();
    value.Dispose();
    case new Later(lambda() => read()) of
      _ => Console.WriteLine("formed")
    end case;
  end Main;
end Program;
