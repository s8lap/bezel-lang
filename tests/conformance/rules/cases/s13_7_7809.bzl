//! case: s13_7_7809
//! doc: spec
//! section: 13.7
//! title: an internal type in the where clause of a public method of a public class is rejected
//! rule: The types named in the parameter's `where` clause are the declarer's, and the rule
//!   covers them.
//! cites: 13.7
//! expect: reject
//! diagnostic: as visible
//! issue: 11382
module Conf;

interface IShape
  method Area(): int;
end IShape;

public class Garage
  public static method Total<T>(x: T): int where T: IShape => x.Area();
end Garage;
