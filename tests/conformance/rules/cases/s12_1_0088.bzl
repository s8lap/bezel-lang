//! case: s12_1_0088
//! doc: spec
//! section: 12.1
//! title: an override that declares a setter over the base class's private setter is rejected
//! rule: An accessor that the override's declaration cannot see, such as a base class's
//!   `private set`, is no override target, by the visibility rule below: the override omits it,
//!   and the base class's own code continues to reach the base accessor.
//! cites: 12.1, 13.6
//! expect: reject
//! diagnostic: accessor
//! issue: 11266
module Conf;

public class Counter
  private _count: int := 0;

  public virtual property Count: int
    get => _count;
    private set => _count := value;
  end Count;
end Counter;

public class Loud: Counter
  public override property Count: int
    get => 1;
    private set => Console.WriteLine("Loud.set");
  end Count;
end Loud;

public class Program
  public static method Main()
    var c: Counter := new Loud();
    Console.WriteLine(c.Count);
  end Main;
end Program;
