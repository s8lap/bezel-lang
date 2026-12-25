//! case: s37_3_7002
//! doc: spec
//! section: 37.3
//! title: disposing a static property's result is rejected
//! rule: A getter is a borrow-producing position — properties and indexers do not
//!   carry `owned` ... so its return is always a borrow ... `Dispose()` or a direct
//!   `DisposeAsync()` call through a borrow is a compile error.
//! cites: 37.3, 36.4
//! expect: reject
//! diagnostic: getter result
//! issue: 11437
//! notes: Harvested from the #11437 review's corpus-candidates
//!   (s37_3_11437_static_property_read's refused twin). The static property
//!   lends the declaring type's static storage (36.4's producers row), so the
//!   read is a borrow and 37.3's borrow-receiver list names "a getter or other
//!   non-`owned` call result"; the disposal is the rule's refusal. The
//!   accepting twin is s37_3_7005, the same read awaited.
module Conf;
import System;
import System.Threading.Tasks;
public class Bx
  private static owned readonly _t: Task := Task.Delay(0);
  public static property Value: Task => Bx._t;
end Bx;
public class Program
  public static method Main(): int
    Bx.Value.Dispose();
    return 0;
  end Main;
end Program;
