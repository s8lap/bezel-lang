//! case: s7_10_7452
//! doc: spec
//! section: 7.10
//! title: an interface bound does not establish defaultable, so a bare T field must be initialized
//! rule: or of any type the constraints in scope do not establish defaultable
//! cites: 7.9, 14.2
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10182
//! notes: harvested from the rev-m02-ff1 review (d02)
module Conf;
public interface IZ
  method Z(): int;
end IZ;
public class Box<T> where T: IZ
  public v: T;
end Box;
