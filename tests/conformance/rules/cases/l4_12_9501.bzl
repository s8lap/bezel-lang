//! case: l4_12_9501
//! doc: stdlib
//! section: 4.12
//! title: a nested drain inside MoveNext uses each source's own enumerator class
//! rule: method GetEnumerator(): owned IEnumerator<T>;
//! cites: 4.12, 5, 14.2, 29.11
//! expect: run
//! output: 2
//!   3
//!   6
//! notes: Harvested from the #9841 review (r43-rev-c270-9841, probe p3_dtor, with the destructor prints
//!   dropped because how many enumerators a terminal creates is not specified). Each Outer.MoveNext
//!   drains a fresh InnerSrc (Count() = 3): _i goes 3 (true), 6 (true), 9 (false), so Count() over
//!   OuterSrc is 2 and the for loop prints 3 and 6. The unrelated Dec enumerator must never be driven in
//!   place of Inner or Outer (base: stack overflow).
module Conf;

public class Dec: IEnumerator<int>
  public constructor() end constructor;
  public method MoveNext(): bool return false; end MoveNext;
  public property Current: int => 0;
end Dec;

public class Inner: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end Inner;

public class InnerSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Inner();
  end GetEnumerator;
end InnerSrc;

public class Outer: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    var s: IEnumerable<int> := new InnerSrc();
    _i := _i + s.Count();
    return _i < 7;
  end MoveNext;
  public property Current: int => _i;
end Outer;

public class OuterSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Outer();
  end GetEnumerator;
end OuterSrc;

public class Program
  public static method Main(): int
    var v: IEnumerable<int> := new OuterSrc();
    Console.WriteLine(v.Count().ToString());
    for var x in v do
      Console.WriteLine(x.ToString());
    end for;
    return 0;
  end Main;
end Program;
