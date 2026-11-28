//! case: s28_3_1_9503
//! doc: spec
//! section: 28.3.1
//! title: a fresh new of a derived source class at an IEnumerable formal is enumerated and then disposed
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 800
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r10_derived_class). DSource inherits
//!   TSource's GetEnumerator, Count() is 4, and 200 calls give 800. Run rows cannot see the leak or the
//!   double free; the base failure is a heap-use-after-free.
module Conf;

public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;

public class TSource: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
end TSource;

public class DSource: TSource
  public constructor() base(); end constructor;
end DSource;

public class Program
  public static method Run(v: IEnumerable<int>): int
    return v.Count();
  end Run;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + Run(new DSource());
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
