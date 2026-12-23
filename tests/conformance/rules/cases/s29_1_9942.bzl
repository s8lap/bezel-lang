//! case: s29_1_9942
//! doc: spec
//! section: 29.1
//! title: two reads of Current in one call both stay readable through IEnumerator<string>
//! rule: `Current` returns the element at the current position.
//! cites: 29.2
//! expect: run
//! stdout: item-number-1/item-number-1
//! issue: 11209
//! notes: issue 11209
module Conf;
import System;
import System.Collections.Generic;
public class EnS: IEnumerator<string>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: string => "item-number-" + _i.ToString();
end EnS;
public class Program
  static method F(a: string, b: string): string => a + "/" + b;
  public static method Main(): int
    using var s := new Src();
    using var c := s.GetEnumerator();
    _ := c.MoveNext();
    Console.WriteLine(F(c.Current, c.Current));
    return 0;
  end Main;
end Program;
public class Src: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string> => new EnS();
end Src;
