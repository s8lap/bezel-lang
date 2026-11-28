//! case: l4_12_9502
//! doc: stdlib
//! section: 4.12
//! title: an inherited GetEnumerator returning an instance of a generic enumerator class drains through it
//! rule: method GetEnumerator(): owned IEnumerator<T>;
//! cites: 4.12, 5, 14.2, 29.11
//! expect: run
//! output: 15
//!   15
//!   15
//! notes: Harvested from the #9841 review (r43-rev-c270-9841, probe p5_generic_inherit). En<int> yields 5
//!   three times, so Sum() over BaseSrc is 15; DerivedSrc inherits the virtual GetEnumerator, so Sum()
//!   and a for loop over it are 15 too. The decoys DecA and DecB must not be driven in place of En<int>
//!   (base: IR verification failure).
module Conf;

public class DecA: IEnumerator<int>
  public constructor() end constructor;
  public method MoveNext(): bool return false; end MoveNext;
  public property Current: int => 0;
end DecA;

public class En<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: T => _v;
end En;

public class BaseSrc: IEnumerable<int>
  public constructor() end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new En<int>(5);
  end GetEnumerator;
end BaseSrc;

public class DerivedSrc: BaseSrc
  public constructor() end constructor;
end DerivedSrc;

public class DecB: IEnumerator<string>
  public constructor() end constructor;
  public method MoveNext(): bool return false; end MoveNext;
  public property Current: string => "";
end DecB;

public class Program
  public static method Main(): int
    var a: IEnumerable<int> := new BaseSrc();
    Console.WriteLine(a.Sum().ToString());
    var b: IEnumerable<int> := new DerivedSrc();
    Console.WriteLine(b.Sum().ToString());
    var c: IEnumerable<int> := new DerivedSrc();
    var n := 0;
    for var x in c do
      n := n + x;
    end for;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
