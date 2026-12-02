//! case: s12_1_9961
//! doc: spec
//! section: 12.1
//! title: an indexer override uses the middle level's T and the root's Pair<T> at the right bindings
//! rule: Visibility, return type, parameter types, and parameter modifiers must match the base member exactly
//! cites: 12.1
//! expect: run
//! stdout: mida,b;X#Y,X
//! issue: 10075
//! notes: Harvested from the #10075 review (rev-m55). Hand-traced above; the review's trace agrees. The review's 200x loop is dropped (the base arm segfaulted, so stdout decides it).
module Conf;
// trace: E: Mid<string>, Mid<T>: B<Pair<T>>, so B's T is Pair<string> and Mid's T is string. Initially _a = Pair(a, b), _m = mid. First read: Pair(MidGet() + Get().A, Get().B) = Pair(mida, b), p0 = (mida, b). Setter with Pair(X, Y): MidPut("X#"), Put(Pair(Y, X)), so _m = X#, _a = Pair(Y, X). Second read: Pair(X# + Y, X) = (X#Y, X). The line is mida,b;X#Y,X.

public record Pair<V>(A: V, B: V);

public class B<T>
  protected _a: T;
  public constructor(a: T)
    _a := a;
  end constructor;
  protected method Get(): T => _a;
  protected method Put(v: T)
    _a := v;
  end Put;
  public virtual property [i: int]: T
    get => _a;
    set => _a := value;
  end;
end B;

public class Mid<T>: B<Pair<T>>
  protected _m: T;
  public constructor(a: Pair<T>, m: T)
    base(a);
    _m := m;
  end constructor;
  protected method MidGet(): T => _m;
  protected method MidPut(v: T)
    _m := v;
  end MidPut;
end Mid;

public class E: Mid<string>
  public constructor()
    base(new Pair<string>("a", "b"), "mid");
  end constructor;
  public override property [i: int]: Pair<string>
    get => new Pair<string>(MidGet() + Get().A, Get().B);
    set => do
      MidPut(value.A + "#");
      Put(new Pair<string>(value.B, value.A));
    end;
  end;
end E;

public class Program
  public static method Main()
    using var e := new E();
    var p0 := e[0];
    e[0] := new Pair<string>("X", "Y");
    var p1 := e[0];
    Console.WriteLine(p0.A + "," + p0.B + ";" + p1.A + "," + p1.B);
  end Main;
end Program;
