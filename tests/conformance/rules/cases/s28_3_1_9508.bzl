//! case: s28_3_1_9508
//! doc: spec
//! section: 28.3.1
//! title: a conditional of two fresh sources at an IEnumerable formal is enumerated and disposed
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11, 20
//! expect: run
//! output: 800
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r09_ternary). Both arms are fresh sources
//!   of four elements, so every call counts 4 and the total is 800. Run rows cannot see the leak or the
//!   double free; the base failure is a heap-use-after-free. Base-green control.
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

public class Program
  public static method Run(v: IEnumerable<int>): int
    return v.Count();
  end Run;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + Run((if i < 100 then new TSource() else new TSource()));
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
