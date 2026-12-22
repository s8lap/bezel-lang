//! case: s28_3_9926
//! doc: spec
//! section: 28.3
//! title: a binding atom whose body is a borrow is rejected at an owned parameter
//! rule: The body's classification, transparently — the atom is not a join
//! cites: 17.15, 28.3
//! expect: reject
//! diagnostic: borrow
//! issue: 11057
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
    using var kept := new I();
    using var l := new LinkedList<I>();
    l.AddLast(kept);
    Eat((var z := 1; l.First!));
    return 0;
  end Main;
end Program;
