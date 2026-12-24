//! case: s29_2_5001
//! doc: spec
//! section: 29.2
//! title: a for variable over a base-typed element dispatches a virtual member to the derived override
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>`
//!   through inheritance), the desugaring is: … var x := __enumerator.Current;
//!   …
//! cites: 29.2, 12.1
//! expect: run
//! stdout: dgdg
//! notes: the variable takes the enumerator's Current type, so the member call is
//!     made on the base type — and a virtual member still reaches the derived
//!     override (§12.1); r49-10009 corpus-candidates/q18_covariant.bzl.
module Conf;
public class An
  public constructor() end constructor;
  public virtual method N(): string => "an";
end An;
public class Dg: An
  public constructor() base(); end constructor;
  public override method N(): string => "dg";
end Dg;
public class EnD: IEnumerator<Dg>
  private owned _d: Dg := new Dg();
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: Dg => _d;
end EnD;
public class Src: IEnumerable<An>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<An>
    return new EnD();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    for var x in new Src() do Console.Write(x.N()); end for;
    Console.WriteLine();
  end Main;
end Program;
