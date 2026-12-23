//! case: s14_2_0046
//! doc: spec
//! section: 14.2
//! title: a recursive generic method over an IEnumerator constraint sums the enumerator values
//! rule: Where a constraint's satisfaction turns on a type parameter in scope, it is
//!   decided at the instantiation site
//! cites: 14.1
//! expect: run
//! stdout: 3
//! issue: 11094
//! notes: rv-10932 probes/s10e_recursive
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public class E: IEnumerator<int>
  private _n: int := 0;
  public property Current: int => _n;
  public method MoveNext(): bool _n := _n + 1; return _n < 3; end MoveNext;
end E;
public class U public static method N<V>(e: V, d: int): int where V: IEnumerator<int> if not e.MoveNext() then return d; end; return N<V>(e, d + e.Current); end N; end U;
public class Program
  public static method Main(): int
    using var e := new E(); Console.WriteLine($"{U.N<E>(e, 0)}");
    return 0;
  end Main;
end Program;
