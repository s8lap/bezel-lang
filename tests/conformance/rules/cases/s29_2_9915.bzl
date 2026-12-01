//! case: s29_2_9915
//! doc: spec
//! section: 29.2
//! title: a generic source's override that returns a standard-library array enumerator drives the
//!   loop
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 12.1, 14.1
//! expect: run
//! output: 5
//!   6
//!   10
//!   20
//! issue: 9897
//! notes: The override returns the enumerator of an Array<int> (stdlib 4.1), while the inherited
//!   method returns a user enumerator class: the loop over the GDer runs the array's elements 5, 6,
//!   and the loop over the GNo runs EnB's 10, 20.
module Conf;
// trace: a holds a GDer: the override returns _arr.GetEnumerator() over [5, 6]: prints 5, 6
// trace: b holds a GNo: the inherited method returns EnB: prints 10, 20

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
    return new EnB();
  end GetEnumerator;
end GSrc;

public class GDer: GSrc<int>
  private _arr: Array<int> := [5, 6];
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return _arr.GetEnumerator();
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
