//! case: s37_3_6404
//! doc: spec
//! section: 37.3
//! title: disposing a property read of a Task-family type is rejected
//! rule: `Dispose()` or a direct `DisposeAsync()` call through a borrow is a compile error. ... The borrow receivers: ... a getter or other non-`owned` call result ...
//! cites: 37.3, 36.4
//! expect: reject
//! diagnostic: borrow
//! notes: r49-m78-11325 corpus-candidates/task_family_getter_11060.bzl.
//!   A property read lends at every type (§36.4's storage row), so the read
//!   is a borrow and §37.3's borrow-receiver list names "a getter or other
//!   non-`owned` call result"; the disposal is the rule's refusal.  The
//!   admitting twin is s36_4_6401, the same read awaited.

module Conf;
import System;
import System.Threading.Tasks;
public class Bx
  public owned T: Task := Task.Delay(0);
  public property TP: Task => this.T;
end Bx;
public class Program
  public static method Main(): int
    using var b := new Bx();
    b.TP.Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
