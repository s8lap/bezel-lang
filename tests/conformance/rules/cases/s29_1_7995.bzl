//! case: s29_1_7995
//! doc: spec
//! section: 29.1
//! title: a class may implement both interfaces and return a separate object
//! rule: `GetEnumerator()` returns a fresh or owned enumerator, so its body may not `return
//!   this;`
//! cites: 29.1, 36.6
//! expect: run
//! output: 0
//!   1
//!   0
//!   1
module Conf;

public class CountUp: IEnumerable<int>, IEnumerator<int>
  private _limit: int;
  private _i: int := -1;

  public constructor(limit: int)
    _limit := limit;
  end constructor;

  public method GetEnumerator(): owned IEnumerator<int>
    return new CountUp(_limit);
  end GetEnumerator;

  public method MoveNext(): bool
    _i := _i + 1;
    return _i < _limit;
  end MoveNext;

  public property Current: int => _i;
end CountUp;

public class Program
  public static method Main()
    using var c := new CountUp(2);
    for var x in c do
      Console.WriteLine(x);
    end for;
    for var x in c do
      Console.WriteLine(x);
    end for;
  end Main;
end Program;
