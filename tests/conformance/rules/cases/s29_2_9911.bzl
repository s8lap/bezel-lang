//! case: s29_2_9911
//! doc: spec
//! section: 29.2
//! title: a for over a source whose enumerator reaches a generic ancestor through a two-level chain
//!   at string
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 12.1
//! expect: run
//! output: mm,mm,
//! issue: 9997
//! notes: Mid: AbsH<string> and AbsH<U>: AbsG<U> compose the substitutions U := string then T := U
//!   (14.1), so the inherited non-virtual Current returns the stored string; two elements "mm"
//!   print as mm,mm,. The string twin of the long case.
module Conf;
// trace: Mid("mm"): MoveNext true twice; Current is the stored string "mm" at T = U = string
// trace: s accumulates "mm," twice and prints mm,mm,

public abstract class AbsG<T>: IEnumerator<T>
  protected _t: T;
  protected _i: int := 0;
  public constructor(t: T) _t := t; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _t;
end AbsG;

public abstract class AbsH<U>: AbsG<U>
  public constructor(t: U) base(t); end constructor;
end AbsH;

public class Mid: AbsH<string>
  public constructor(t: string) base(t); end constructor;
end Mid;

public class Src: IEnumerable<string>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new Mid("mm");
  end GetEnumerator;
end Src;

public class Program
  public static method Main()
    using var d := new Src();
    var s := "";
    for var x in d do
      s := s + x + ",";
    end;
    Console.WriteLine(s);
  end Main;
end Program;
