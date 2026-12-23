//! case: s28_3_6_0014
//! doc: spec
//! section: 28.3.6
//! title: a witness of a bare-T interface member lends only from the parameters the member counts
//! rule: a witness of `static method Pick(a: T, b: Key): T` lends from `a` alone, although it is written with a
//!   class type
//! cites: 28.3.6, 11.8
//! expect: reject
//! diagnostic: `b`
//! issue: 3054
module Conf;

public interface IPick<T>
  static method Pick(a: T, b: Res): T;
end IPick;

public class Res: IPick<Res>
  public static method Pick(a: Res, b: Res): Res => b;
end Res;
