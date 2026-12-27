//! case: s29_1_7991
//! doc: spec
//! section: 29.1
//! title: an alias of this may not be returned from GetEnumerator
//! rule: `GetEnumerator()` returns a fresh or owned enumerator, so its body may not `return
//!   this;`
//! cites: 29.1, 36.6
//! expect: reject
//! diagnostic: borrow
module Conf;

public class CountUp: IEnumerable<int>, IEnumerator<int>
  private _limit: int;
  private _i: int := -1;

  public constructor(limit: int)
    _limit := limit;
  end constructor;

  public method GetEnumerator(): owned IEnumerator<int>
    var t := this;
    return t;
  end GetEnumerator;

  public method MoveNext(): bool
    _i := _i + 1;
    return _i < _limit;
  end MoveNext;

  public property Current: int => _i;
end CountUp;

public class Program
  public static method Main()
    using var c := new CountUp(3);
    for var x in c do
      Console.WriteLine(x);
    end for;
  end Main;
end Program;
