//! case: s29_2_9410
//! doc: spec
//! section: 29.2
//! title: a conditional over a base enumerator and a subclass overriding MoveNext: for-in runs the override
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 28.2, 8.4
//! expect: run
//! output: 6
//!   20
//!   6
//!   20
//! notes: Harvested from the #9858 review (r43-rev-c278-9858, probe g3). EnV yields 1+2+3=6 (i
//!   advances by 1 while i<=3). EnVSub overrides MoveNext, advancing i by 2 while i<=8, so
//!   Current (inherited, reads i) is 2+4+6+8=20. The for-in calls MoveNext on the returned
//!   object, so the override runs. Base: 6 6 6 20. Green on staging (fix #9858).
module Conf;
public class EnV: IEnumerator<int>
  protected _i: int := 0;
  public constructor() end constructor;
  public virtual method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnV;
public class EnVSub: EnV
  public constructor() end constructor;
  public override method MoveNext(): bool
    _i := _i + 2;
    return _i <= 8;
  end MoveNext;
end EnVSub;
public class Src: IEnumerable<int>
  private _b: bool;
  public constructor(b: bool) _b := b; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return (if _b then new EnVSub() else new EnV());
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    using var a: IEnumerable<int> := new Src(false);
    using var b: IEnumerable<int> := new Src(true);
    var n := 0;
    for var x in a do n := n + x; end for;
    Console.WriteLine(n);
    n := 0;
    for var x in b do n := n + x; end for;
    Console.WriteLine(n);
    n := 0;
    for var x in new Src(false) do n := n + x; end for;
    Console.WriteLine(n);
    n := 0;
    for var x in new Src(true) do n := n + x; end for;
    Console.WriteLine(n);
  end Main;
end Program;
