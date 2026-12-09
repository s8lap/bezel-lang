//! case: s7_9_7451
//! doc: spec
//! section: 7.9
//! title: a constructor that assigns the bare T field on only one path does not satisfy must-initialize
//! rule: no non-nullable field is ever observed unset
//! cites: 7.10
//! expect: reject
//! diagnostic: non-nullable field
//! issue: 10182
//! notes: harvested from the rev-m02-ff1 review (d03)
module Conf;
public class Box<T>
  public v: T;
  public constructor(x: T, b: bool)
    if b then
      v := x;
    end if;
  end constructor;
end Box;
