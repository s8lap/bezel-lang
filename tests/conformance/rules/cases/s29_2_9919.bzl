//! case: s29_2_9919
//! doc: spec
//! section: 29.2
//! title: a for over a source of two enumerator classes disposes each enumerator as the class it is
//! rule: Both `__source` and `__enumerator` are disposed on every exit path
//! cites: 29.2, 14.1, 28.1
//! expect: run
//! output: dtorA
//!   dtorB
//!   15
//! issue: 9995
//! notes: Harvested from the #9995 review (rev-m27, probe p7_dispose; written fresh from 29.2). Each
//!   enumerator class has its own destructor that prints its name; the enumerator the loop got is
//!   disposed when the loop ends, so the class that ran is the class whose destructor prints. EnA also
//!   owns a field (disposal reaches it) and EnB carries a string.
module Conf;
// trace: k = 0: Two<string>("abc", 0) gives EnA, two items of length 3, acc 6; the loop ends and EnA is
// trace: disposed: "dtorA". k = 1: EnB, three items, acc 15; "dtorB". Then 15 is printed

public class Tok
  public N: int := 0;
end Tok;

public class EnA<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  private owned _tok: Tok := new Tok();
  public constructor(v: T)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    _tok.N := _tok.N + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
  destructor
    Console.WriteLine("dtorA");
  end destructor;
end EnA;

public class EnB<T>: IEnumerator<T>
  private _pad: long := 0L;
  private _v: T;
  private _j: int := 0;
  private _s: string := "bb";
  public constructor(v: T)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _j := _j + 1;
    return _j <= 3;
  end MoveNext;
  public property Current: T => _v;
  destructor
    Console.WriteLine("dtorB");
  end destructor;
end EnB;

public class Two<T>: IEnumerable<T>
  private _v: T;
  private _k: int;
  public constructor(v: T, k: int)
    _v := v;
    _k := k;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _k = 0 then return new EnA<T>(_v); end if;
    return new EnB<T>(_v);
  end GetEnumerator;
end Two;

public class Program
  public static method Main()
    var acc := 0;
    for var k in 0 ..< 2 do
      using var n := new Two<string>("abc", k);
      for var x in n do
        acc := acc + x.Length;
      end for;
    end for;
    Console.WriteLine(acc.ToString());
  end Main;
end Program;
