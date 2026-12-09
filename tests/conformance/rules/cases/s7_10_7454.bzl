//! case: s7_10_7454
//! doc: spec
//! section: 7.10
//! title: where T: new() alone does not establish defaultable, so a bare T field must be initialized
//! rule: or of any type the constraints in scope do not establish defaultable
//! cites: 7.9, 14.2, 17.11
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10182
//! notes: harvested from the rev-m02-ff1 review (e04)
module Conf;
public class Box<T> where T: new()
  public v: T;
  public constructor()
  end constructor;
end Box;
