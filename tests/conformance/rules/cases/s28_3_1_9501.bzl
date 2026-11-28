//! case: s28_3_1_9501
//! doc: spec
//! section: 28.3.1
//! title: a fresh new source passed to a constructor's IEnumerable parameter is enumerated and then disposed
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 800
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r05_ctor_arg). Count() over the four-
//!   element source is 4, and 200 constructions give 800. Run rows cannot see the leak or the double
//!   free; the base failure is a heap-use-after-free.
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

public class Holder
  public N: int;
  public constructor(v: IEnumerable<int>)
    N := v.Count();
  end constructor;
end Holder;

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder(new TSource());
      total := total + h.N;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
