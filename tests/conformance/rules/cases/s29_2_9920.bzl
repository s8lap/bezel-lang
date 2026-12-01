//! case: s29_2_9920
//! doc: spec
//! section: 29.2
//! title: two enumerator classes over one generic ancestor each read Current at their own base binding
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: 10000000014 ssss
//! issue: 10005
//! notes: Harvested from the #10005 review (rev-m30m34, probe B_two_leaves_same_generic_ancestor, which
//!   spells Current as a method: re-spelled here as the `property Current` that IEnumerator<T>
//!   declares, written fresh from 29.2 and 14.1). MidL and MidL2 both derive from AbsG<long>, MidS from
//!   AbsG<string>: the inherited MoveNext and Current run at each leaf's own binding (14.1), through a
//!   source that returns one leaf or another by a flag.
module Conf;
// trace: Src with _flag false returns MidL2(7): two elements of 7, n = 14. With the flag true it returns
// trace: MidL(5000000000): n = 14 + 10000000000 = 10000000014. Src2 returns MidS("ss"): two elements, "ss" + "ss" = "ssss"

public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T)
    _t := t;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;

public class MidL: AbsG<long>
  public constructor(t: long)
    base(t);
  end constructor;
end MidL;

public class MidL2: AbsG<long>
  public constructor(t: long)
    base(t);
  end constructor;
end MidL2;

public class MidS: AbsG<string>
  public constructor(t: string)
    base(t);
  end constructor;
end MidS;

public class Src: IEnumerable<long>
  public _flag: bool := false;
  public method GetEnumerator(): owned IEnumerator<long>
    if _flag then return new MidL(5000000000L); end if;
    return new MidL2(7L);
  end GetEnumerator;
end Src;

public class Src2: IEnumerable<string>
  public virtual method GetEnumerator(): owned IEnumerator<string>
    return new MidS("ss");
  end GetEnumerator;
end Src2;

public class Program
  public static method Main()
    using var d := new Src();
    var n: long := 0;
    for var x in d do
      n := n + x;
    end for;
    d._flag := true;
    for var x in d do
      n := n + x;
    end for;
    using var e := new Src2();
    var s := "";
    for var x in e do
      s := s + x;
    end for;
    Console.WriteLine(n.ToString() + " " + s);
  end Main;
end Program;
