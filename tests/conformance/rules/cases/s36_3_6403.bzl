//! case: s36_3_6403
//! doc: spec
//! section: 36.3
//! title: a variable that holds default(R?) takes an owned value
//! rule: A LHS holding no classified value is not state-matched
//! cites: 7.9, 17.11, 36.3
//! expect: run
//! output: 3
//! issue: 9707
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;

public class Program
  public static method Main()
    var x := default(R?);
    x := new R(3);
    Console.WriteLine(x!.N);
    x!.Dispose();
  end Main;
end Program;
