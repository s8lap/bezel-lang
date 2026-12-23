//! case: s28_14_9992
//! doc: spec
//! section: 28.14
//! title: a static owned field is not an owned field of this for bounding a scoped callback
//! rule: a call whose return is `owned` and is directly assigned to (or initializes) an `owned`
//!   field of `this` → `this`
//! expect: reject
//! diagnostic: scoped
//! issue: 11006
module Conf;
import System.Threading;
import System;
import System.Threading.Tasks;
public class K
  public static async method RunA(tok: Task, scoped h: () -> ()): owned Task
    await tok;
    h();
  end RunA;
  private static owned _t: Task? := null;
  private _n: int := 5;
  public constructor() end constructor;
  public method Hit() Console.WriteLine(_n); end Hit;
  public method M(t: Task) _t := K.RunA(t, lambda() => this.Hit()); end M;
end K;
public class Program
  public static method Main(): int
    using var tcs := new TaskCompletionSource<int>();
    using var k := new K();
    k.M(tcs.Task);
    tcs.SetResult(1);
    return 0;
  end Main;
end Program;
