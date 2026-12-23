//! case: s28_3_6_0015
//! doc: spec
//! section: 28.3.6
//! title: a static operator without `owned` lends and may not return a new object
//! rule: A fresh owned value, and a borrow of a local, of an `owned` parameter or of a temporary, is rejected at the return
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: owned
//! issue: 3054
module Conf;

public class Money(n: int)
  public property N: int => n;
  public static method operator +(a: Money, b: Money): Money => new Money(a.N + b.N);
end Money;
