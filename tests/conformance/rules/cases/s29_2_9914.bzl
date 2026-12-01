//! case: s29_2_9914
//! doc: spec
//! section: 29.2
//! title: a for over an abstract generic source chain runs each leaf's own override
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 12.1, 14.1
//! expect: run
//! output: 10
//!   20
//!   1
//!   2
//!   3
//!   100
//! issue: 9897
//! notes: AbsG<U> declares GetEnumerator abstract and MidG<U> overrides it; LeafS overrides it
//!   again and LeafL overrides LeafS's, while LeafI inherits MidG's. Each loop runs the enumerator
//!   of the leaf's own most specific override, whatever the generic static type of the source.
module Conf;
// trace: a: AbsG<string> holds a LeafS: its override returns EnB: 10, 20
// trace: b: AbsG<int> holds a LeafI, which inherits MidG's override: EnA: 1, 2, 3
// trace: c: MidG<string> holds a LeafL: its override returns EnC: 100 (one element)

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

public class EnC: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 1;
  end MoveNext;
  public property Current: int => _i * 100;
end EnC;

public abstract class AbsG<U>: IEnumerable<int>
  public abstract method GetEnumerator(): owned IEnumerator<int>;
end AbsG;

public class MidG<U>: AbsG<U>
  public constructor() end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnA();
  end GetEnumerator;
end MidG;

public class LeafS: MidG<string>
  public constructor() base(); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end LeafS;

public class LeafI: MidG<int>
  public constructor() base(); end constructor;
end LeafI;

public class LeafL: LeafS
  public constructor() base(); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new EnC();
  end GetEnumerator;
end LeafL;

public class Program
  public static method Main()
    using var a: AbsG<string> := new LeafS();
    for var x in a do
      Console.WriteLine(x);
    end;
    using var b: AbsG<int> := new LeafI();
    for var x in b do
      Console.WriteLine(x);
    end;
    using var c: MidG<string> := new LeafL();
    for var x in c do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
