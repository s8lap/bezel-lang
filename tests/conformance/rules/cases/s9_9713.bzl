//! case: s9_9713
//! doc: spec
//! section: 9
//! title: a record implementing IEnumerable<int> converts to the interface and is enumerated
//! rule: A record may implement any number of interfaces
//! cites: 8.6, 29.2, 9.6
//! expect: run
//! stdout: 3
//! issue: 11230
//! notes: issue 11230
module Conf;
import System;
import System.Collections.Generic;
public class E: IEnumerator<int>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i;
end E;
public record Rc(X: int): IEnumerable<int>
  public method GetEnumerator(): owned IEnumerator<int> => new E();
end Rc;
public class Program
  static method S(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end S;
  public static method Main(): int
    Console.WriteLine(S(new Rc(7)));
    return 0;
  end Main;
end Program;
