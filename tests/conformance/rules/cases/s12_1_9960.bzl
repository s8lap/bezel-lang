//! case: s12_1_9960
//! doc: spec
//! section: 12.1
//! title: an indexer override under a swapped generic ancestor reads and writes at the substituted types
//! rule: Visibility, return type, parameter types, and parameter modifiers must match the base member exactly
//! cites: 12.1
//! expect: run
//! stdout: yo!/42|yo!/42
//! issue: 10075
//! notes: Harvested from the #10075 review (rev-m55). Hand-traced, as the review's was. A swapped parameter order keeps the substituted types distinct (string vs int) at each level.
module Conf;
// trace: E: Mid<int, string> binds P = int, Q = string, so Mid's base B<Q, P> is B<string, int>: X = string, Y = int. The constructor chain stores _x = "s", _y = 42. e[0] := "hi" runs E's setter, PutX("hi!"), then b[1] := "yo" dispatches virtually to the same setter, _x = "yo!". Each getter returns "yo!/42", so the line is yo!/42|yo!/42.

public class B<X, Y>
  protected _x: X;
  protected _y: Y;
  public constructor(x: X, y: Y)
    _x := x;
    _y := y;
  end constructor;
  protected method GetX(): X => _x;
  protected method GetY(): Y => _y;
  protected method PutX(v: X)
    _x := v;
  end PutX;
  public virtual property [i: int]: X
    get => _x;
    set => _x := value;
  end;
end B;

public class Mid<P, Q>: B<Q, P>
  public constructor(p: P, q: Q)
    base(q, p);
  end constructor;
end Mid;

public class E: Mid<int, string>
  public constructor()
    base(42, "s");
  end constructor;
  public override property [i: int]: string
    get => GetX() + "/" + GetY().ToString();
    set => PutX(value + "!");
  end;
end E;

public class Program
  public static method Main()
    using var e := new E();
    e[0] := "hi";
    var b: B<string, int> := e;
    b[1] := "yo";
    Console.WriteLine(e[0] + "|" + b[1]);
  end Main;
end Program;
