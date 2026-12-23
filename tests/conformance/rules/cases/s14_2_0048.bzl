//! case: s14_2_0048
//! doc: spec
//! section: 14.2
//! title: generic enumerator subclasses read at two element types through an IEnumerator bound
//! rule: a type parameter to an interface or class its constraints guarantee
//!   conformance to ([§14.2](#sec-constraints) — a type-bound constraint
//!   `where T: IFoo`/`where T: SomeClass`, directly or through a `where T: U`
//!   chain): inside the generic body a `T`-typed value converts to the bound
//! cites: 14.1, 12.1, 5.1
//! expect: run
//! output: h1
//!   h1
//!   h1
//!   h1
//!   7000000000
//!   7000000000
//!   1.5
//!   1.5
//! issue: 11094
//! notes: rv-10932 probes/e05_genbase
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class G<T>: IEnumerator<T>
  private _v: T;
  private _n: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public virtual property Current: T => _v;
  public virtual method MoveNext(): bool _n := _n + 1; return _n < 3; end MoveNext;
end G;
public class H: G<string>
  public constructor() base("b"); end constructor;
  public override property Current: string => $"h{1}";
end H;
public class K: G<long>
  public constructor() base(7_000_000_000L); end constructor;
end K;
public class U public static method N<X, T>(e: T) where T: IEnumerator<X> while e.MoveNext() do var c := e.Current; Console.WriteLine($"{c}"); end; end N; end U;
public class Program
  public static method Main(): int
    using var h := new H(); U.N<string, H>(h); using var h2 := new H(); U.N<string, G<string>>(h2); using var k := new K(); U.N<long, K>(k); using var g := new G<double>(1.5); U.N<double, G<double>>(g);
    return 0;
  end Main;
end Program;
