//! case: s30_3_9960
//! doc: spec
//! section: 30.3
//! title: reading Result of a completed OwningTask at an owned parameter transfers the result
//! rule: reading it on a completed task in an owned-consuming position transfers ownership of the result to the reader exactly as `await` does
//! cites: 30.3, 30.5
//! expect: run
//! output: eat\ndisposed\nend
module Conf;

public class I: IDisposable
  public N: int := 7;
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Program
  public static method Eat(owned i: I)
    Console.WriteLine("eat");
  end Eat;
  public static method Main(): int
    using var t := Task.FromOwnedResult<I>(new I());
    Eat(t.Result);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
