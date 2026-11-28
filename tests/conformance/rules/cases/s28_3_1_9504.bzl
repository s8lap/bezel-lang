//! case: s28_3_1_9504
//! doc: spec
//! section: 28.3.1
//! title: an owned call result, a borrowed local and a fresh new in one call are each enumerated
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in reverse
//!   production order
//! cites: 28.3.11, 28.3.1, 29.11
//! expect: run
//! output: 2400
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r12_owned_call_method_mixed). Each of the
//!   three arguments counts 4 elements, so a call gives 12 and 200 calls give 2400; the bound local keep
//!   stays live across all 200 calls. Run rows cannot see the leak or the double free; the base failure
//!   is a heap-use-after-free.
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
  public static method Make(): owned TSource
    return new TSource();
  end Make;

  public static method Run3(a: IEnumerable<int>, b: IEnumerable<int>, c: IEnumerable<int>): int
    return a.Count() + b.Count() + c.Count();
  end Run3;

  public static method Main(): int
    using var keep := new TSource();
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + Run3(Make(), keep, new TSource());
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
