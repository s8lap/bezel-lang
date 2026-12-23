//! case: s14_2_0045
//! doc: spec
//! section: 14.2
//! title: a type parameter of a generic class forwarded to a constrained generic class keeps the members
//! rule: Where a constraint's satisfaction turns on a type parameter in scope, it is
//!   decided at the instantiation site
//! cites: 14.1
//! expect: run
//! stdout: v1
//! issue: 11094
//! notes: rv-10932 probes/s10c_class_generic
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class E: IEnumerator<string>
  private _n: int := 0;
  public property Current: string => $"v{_n}";
  public method MoveNext(): bool _n := _n + 1; return _n < 3; end MoveNext;
end E;
public class W<T> where T: IEnumerator<string>
  public method N(e: T): string _ := e.MoveNext(); return e.Current; end N;
end W;
public class V<T> where T: IEnumerator<string>
  public method M(e: T): string using var w := new W<T>(); return w.N(e); end M;
end V;
public class Program
  public static method Main(): int
    using var e := new E(); using var v := new V<E>(); Console.WriteLine(v.M(e));
    return 0;
  end Main;
end Program;
