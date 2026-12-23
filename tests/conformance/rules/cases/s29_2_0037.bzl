//! case: s29_2_0037
//! doc: spec
//! section: 29.2
//! title: a for over a source with closed generic enumerator ancestors drives the overriding members
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through inheritance), the desugaring is:
//! cites: 29.2, 14.2, 14.1
//! expect: run
//! output: mmmm
//!   LLLLLL
//!   GGGGGG
//! notes: Harvested from the #9937/#9838 review (rev-c10-9935, probe p06c_literal_current, without the LINQ
//!   operators and the 200x loop). Src is an IEnumerable<string> whose GetEnumerator returns, by its
//!   field k, a Mid (a non-generic class deriving from the closed AbsG<string>), a Leaf (deriving from Mid
//!   and overriding MoveNext and Current) or a Leaf2<long> (a generic class deriving from Leaf). Trace.
//!   Mid: MoveNext allows 2 steps, Current is "mm": "mmmm". Leaf: 3 steps, "LL": "LLLLLL". Leaf2<long>
//!   inherits Leaf's 3-step MoveNext and overrides Current to "GG": "GGGGGG".
module Conf;

public abstract class AbsG<T>: IEnumerator<string>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public abstract method MoveNext(): bool;
  public abstract readonly property Current: string;
end AbsG;

public class Mid: AbsG<string>
  public constructor(t: string) base(t); end constructor;
  public override method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public override property Current: string => "mm";
end Mid;

public class Leaf: Mid
  public constructor(t: string) base(t); end constructor;
  public override method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public override property Current: string => "LL";
end Leaf;

public class Leaf2<U>: Leaf
  private _u: U;
  public constructor(t: string, u: U) base(t); _u := u; end constructor;
  public override property Current: string => "GG";
end Leaf2;

public class Src: IEnumerable<string>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  private method MkL(): owned AbsG<string>
    return new Leaf("b");
  end MkL;
  private method MkG(): owned AbsG<string>
    return new Leaf2<long>("c", 9L);
  end MkG;
  public virtual method GetEnumerator(): owned IEnumerator<string>
    if _k = 0 then return new Mid("a"); end if;
    if _k = 1 then return MkL(); end if;
    return MkG();
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    for var k in 0..<3 do
      using var d := new Src(k);
      var line := "";
      for var x in d do line := line + x; end for;
      Console.WriteLine(line);
    end for;
  end Main;
end Program;
