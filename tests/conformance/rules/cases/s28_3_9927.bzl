//! case: s28_3_9927
//! doc: spec
//! section: 28.3
//! title: reassigning an owned local from a property read is rejected
//! rule: Assigning a borrow to an owned-state LHS, or an owned value to a borrowed-state LHS, is rejected
//! cites: 28.3
//! expect: reject
//! diagnostic: borrow
//! issue: 8164
module Conf;

public class I: IDisposable
  public N: int := 7;
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Program
  public static method Main(): int
    using var kept := new I();
    using var l := new LinkedList<I>();
    l.AddLast(kept);
    var x := new I();
    x := l.First!;
    x.Dispose();
    return 0;
  end Main;
end Program;
