//! case: s14_2_0047
//! doc: spec
//! section: 14.2
//! title: a chained constraint where T: B and B: IEnumerator<string> keeps the enumerator members
//! rule: Inside the body, a `T`-typed value is usable in any `U`-typed
//!   position, and `T` conforms to every interface that `U`'s own constraints
//!   guarantee; an unconstrained `U` contributes only `Object`'s surface.
//! cites: 14.1
//! expect: run
//! stdout: v1
//! issue: 11094
//! notes: rv-10932 probes/e24_chain_bound
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class E: IEnumerator<string>
  private _n: int := 0;
  public property Current: string => $"v{_n}";
  public method MoveNext(): bool _n := _n + 1; return _n < 3; end MoveNext;
end E;
public class U public static method N<B, T>(e: T): string where T: B where B: IEnumerator<string> _ := e.MoveNext(); return e.Current; end N; end U;
public class Program
  public static method Main(): int
    using var e := new E(); Console.WriteLine(U.N<E, E>(e));
    return 0;
  end Main;
end Program;
