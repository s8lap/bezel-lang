//! case: s29_2_9912
//! doc: spec
//! section: 29.2
//! title: a virtual T-typed Current overridden at long by the enumerator class is read through the
//!   override
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 123,123,
//! issue: 9997
//! notes: Admitting twin: the ancestor's Current is virtual and Mid overrides it at long, so the
//!   loop reads the override (12.1), 123 each time, whatever _t holds.
module Conf;
// trace: Current is virtual in AbsG<T>; Mid overrides it with 123L; the for loop's Current call runs the override
// trace: two MoveNext successes: 123L each, s = "123,123,"

public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public virtual property Current: T => _t;
end AbsG;

public class Mid: AbsG<long>
  public constructor(t: long) base(t); end constructor;
  public override property Current: long => 123L;
end Mid;

public class Src: IEnumerable<long>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<long>
    return new Mid(5000000000L);
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var s := "";
    for var x in d do
      s := s + x.ToString() + ",";
    end;
    Console.WriteLine(s);
  end Main;
end Program;
