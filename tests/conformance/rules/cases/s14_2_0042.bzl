//! case: s14_2_0042
//! doc: spec
//! section: 14.2
//! title: a type parameter forwarded to a second constrained generic method keeps the interface members
//! rule: Where a constraint's satisfaction turns on a type parameter in scope, it is
//!   decided at the instantiation site
//! cites: 14.1
//! expect: run
//! stdout: v1
//! issue: 11094
//! notes: rv-10932 probes/s10_enum_two_level
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class E: IEnumerator<string>
  private _n: int := 0;
  public property Current: string => $"v{_n}";
  public method MoveNext(): bool _n := _n + 1; return _n < 3; end MoveNext;
end E;
public class U public static method N<V>(e: V): string where V: IEnumerator<string> _ := e.MoveNext(); return e.Current; end N; public static method M<T>(e: T): string where T: IEnumerator<string> => N<T>(e); end U;
public class Program
  public static method Main(): int
    using var e := new E(); Console.WriteLine(U.M<E>(e));
    return 0;
  end Main;
end Program;
