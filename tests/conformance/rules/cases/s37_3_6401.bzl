//! case: s37_3_6401
//! doc: spec
//! section: 37.3
//! title: base.DisposeAsync in a DisposeAsync override is admitted
//! rule: in the body of a `DisposeAsync` override itself, not in a lambda nested in it, `base.DisposeAsync()` is §37.9 step 2's chain, not a disposal of `this`, and is admitted
//! cites: 37.3, 37.9
//! expect: run
//! stdout: async
//! notes: r49-m78-11325 corpus-candidates/base_chain_in_a_disposeasync_override_11325.bzl.
//!   The chained `base.DisposeAsync()` in the body of the `DisposeAsync`
//!   override is the one this-rooted disposal §37.3 admits; the base's body
//!   prints "async", which is the first line of standard output.

module Conf;
import System;
import System.Threading.Tasks;
public class B: IAsyncDisposable
  public async virtual method DisposeAsync(): Task
    Console.WriteLine("async");
  end DisposeAsync;
end B;
public class D: B
  public async override method DisposeAsync(): Task
    await base.DisposeAsync();
  end DisposeAsync;
end D;
public class Program
  public static async method Main(): Task<int>
    await using var d := new D();
    return 0;
  end Main;
end Program;
