//! case: l4_19_9910
//! doc: stdlib
//! section: 4.19
//! title: FrozenArray<int> satisfies a where T: sendable constraint
//! rule: `FrozenArray<T>` is sendable
//! cites: 14.2, 30.14
//! expect: accept
//! issue: 10115
module Conf;

import System.Collections;
public class G<T> where T: sendable
  public constructor() end constructor;
end G;

public class Program
  public static method Make(): owned G<FrozenArray<int>>
    return new G<FrozenArray<int>>();
  end Make;
end Program;
