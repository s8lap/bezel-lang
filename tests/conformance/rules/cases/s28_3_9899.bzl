//! case: s28_3_9899
//! doc: spec
//! section: 28.3
//! title: a T-typed property read in a generic body is a borrow at an owned T parameter
//! rule: Property access `obj.P` (instance getter) | Borrowed (source: `obj`)
//! cites: 28.3, 28.8
//! expect: reject
//! diagnostic: borrow
//! issue: 9189
module Conf;

public class I: IDisposable
  public N: int := 7;
  destructor
    Console.WriteLine("disposed");
  end;
end I;
public class Q
  public static method Take<T>(owned v: T)
    Console.WriteLine("take");
  end Take;
  public static method F<T>(l: LinkedList<T>)
    Take<T>(l.FirstNode!.Value);
  end F;
end Q;
public class Program
  public static method Main(): int
    using var kept := new I();
    using var l := new LinkedList<I>();
    l.AddLast(kept);
    Q.F<I>(l);
    return 0;
  end Main;
end Program;
