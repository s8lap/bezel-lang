//! case: s29_2_9913
//! doc: spec
//! section: 29.2
//! title: a for over a generic source class runs the override's enumerator, else the inherited one
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 12.1, 14.1
//! expect: run
//! output: 10
//!   20
//!   1
//!   2
//!   3
//! issue: 9897
//! notes: GetEnumerator is a virtual call on the source (29.2, 12.1): GDer overrides it and its
//!   enumerator (EnB: 10, 20) drives the loop, while GNo inherits GSrc<int>'s (EnA: 1, 2, 3). The
//!   source class is generic (GSrc<T>) and the static type of both sources is GSrc<int>. Pinned by
//!   #9897.
module Conf;
// trace: a holds a GDer; the loop calls a.GetEnumerator(), which dispatches to GDer's override: EnB yields 10, 20
// trace: b holds a GNo, which inherits GetEnumerator from GSrc<int>: EnA yields 1, 2, 3

public class EnA: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnA;

public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;

public class GSrc<T>: IEnumerable<int>
  private _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnA();
  end GetEnumerator;
end GSrc;

public class GDer: GSrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end GDer;

public class GNo: GSrc<int>
  public constructor(tag: int) base(tag); end constructor;
end GNo;

public class Program
  public static method Main()
    using var a: GSrc<int> := new GDer(1);
    for var x in a do
      Console.WriteLine(x);
    end;
    using var b: GSrc<int> := new GNo(1);
    for var x in b do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
