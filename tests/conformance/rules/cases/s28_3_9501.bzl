//! case: s28_3_9501
//! doc: spec
//! section: 28.3
//! title: a borrowed owned-field source passed twice is still enumerated each time
//! rule: the holder is not responsible for disposal; the reference is valid only for as long as some other
//!   holder (the *source*) keeps the object alive
//! cites: 28.3.1, 28.3.11, 28.5
//! expect: run
//! output: 1600
//! notes: Harvested from the #9827 review (r43-rev-c263-9827, probe r07_owned_field_arg). The source is read
//!   from an owned field, a borrow, so passing it twice counts 4 each time: 8 per iteration and 1600 in
//!   all. Run rows cannot see the leak or the double free; the base failure is a heap-use-after-free.
//!   Base-green control: a borrowed source is not an unbound temporary.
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
  public owned Src: TSource;
  public constructor() Src := new TSource(); end constructor;
end Holder;

public class Program
  public static method Run(v: IEnumerable<int>): int
    return v.Count();
  end Run;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      total := total + Run(h.Src);
      total := total + Run(h.Src);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
