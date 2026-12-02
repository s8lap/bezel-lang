//! case: s22_2_9211
//! doc: spec
//! section: 22.2
//! title: an expression-bodied method returning a T-element array literal at Array<U> is rejected
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 15.4, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10085
//! notes: Harvested by R44 h09 from the c32b review probe; verdict traced from the cited sentence.
module Conf;
// trace: An arrow body is the block `{ return expression; }`, so `=> [t]` is `return [t];` against owned Array<U>: the element t has type T, and T does not convert to U (no row of the conversion list; no constraint). The block spelling is rejected for the same reason.

public class Util
  public static method F<T, U>(t: T): owned Array<U> => [t];
end Util;
