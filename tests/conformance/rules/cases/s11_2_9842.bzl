//! case: s11_2_9842
//! doc: spec
//! section: 11.2
//! title: a method Current() does not implement the property Current of IEnumerator<T>
//! rule: a method `Current()` does not implement the `Current` of `IEnumerator<T>`
//! cites: 11.2, 29.1
//! expect: reject
//! diagnostic: Current
//! issue: 11133
module Conf;

import System.Collections.Generic;

public class Three: IEnumerator<int>
  private _i: int := 0;

  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;

  public method Current(): int => _i;
end Three;
