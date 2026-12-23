//! case: s12_1_0087
//! doc: spec
//! section: 12.1
//! title: an override omits a private setter it cannot see, and the base's own store reaches the base setter
//! rule: An accessor that the override's declaration cannot see, such as a base class's
//!   `private set`, is no override target, by the visibility rule below: the override omits it,
//!   and the base class's own code continues to reach the base accessor.
//! cites: 12.1, 13.6
//! expect: run
//! output: 20 2
//! issue: 11266
module Conf;

public class Counter
  private _count: int := 0;

  public virtual property Count: int
    get => _count;
    private set => _count := value;
  end Count;

  public method Step()
    Count := _count + 1;
  end Step;

  public method Stored(): int => _count;
end Counter;

public class Scaled: Counter
  public override property Count: int
    get => base.Count * 10;
  end Count;
end Scaled;

public class Program
  public static method Main()
    using var s := new Scaled();
    var c: Counter := s;
    c.Step();
    c.Step();
    Console.WriteLine($"{c.Count} {c.Stored()}");
  end Main;
end Program;
