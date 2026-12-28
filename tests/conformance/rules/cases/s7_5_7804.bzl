//! case: s7_5_7804
//! doc: spec
//! section: 7.5
//! title: a member that returns a type parameter gives a nullable result in a chain
//! rule: In a generic body, a member that returns a type parameter `T` gives `T?`
//! cites: 7.5
//! expect: reject
//! diagnostic: nullable
//! issue: 11380
module Conf;

public class Box<T>
  private _v: T;

  public constructor(v: T)
    _v := v;
  end constructor;

  public method Get(): T => _v;
end Box;

public class Reader
  public static method Read<T>(b: Box<T>?): T
    return b?.Get();
  end Read;
end Reader;
