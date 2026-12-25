//! case: s36_4_6401
//! doc: spec
//! section: 36.4
//! title: a property read of a Task-family type is a borrow, and awaiting it is admitted
//! rule: Property access `obj.P` (instance getter) | Borrowed (source: `obj`). Getters are borrow-producing positions — a getter may not return a fresh owned value (§37.3).
//! cites: 36.4, 37.3, 30.5
//! expect: run
//! stdout: end
//! notes: r49-m78-11325 corpus-candidates/task_family_getter_await_11060.bzl.
//!   The same read as s37_3_6404, awaited instead of disposed: a borrow is
//!   not a disposal, so the await is admitted (§30.5: it "neither consumes nor
//!   disposes it") and the program prints "end".

module Conf;
import System;
import System.Threading.Tasks;
public class Bx
  public owned T: Task := Task.Delay(0);
  public property TP: Task => this.T;
end Bx;
public class Program
  public static async method Main(): Task<int>
    using var b := new Bx();
    await b.TP;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
