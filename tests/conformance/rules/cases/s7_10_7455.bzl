//! case: s7_10_7455
//! doc: spec
//! section: 7.10
//! title: an inline [3]T field under an unconstrained T must be initialized
//! rule: or of any type the constraints in scope do not establish defaultable
//! cites: 7.9, 14.2, 17.11
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10231
//! notes: harvested from the rev-m02-ff1 review (e07); the section's own sentence names an inline array [3]T among the types it covers
module Conf;
public class Box<T>
  public v: [3]T;
  public constructor()
  end constructor;
end Box;
