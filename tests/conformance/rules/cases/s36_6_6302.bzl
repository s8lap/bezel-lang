//! case: s36_6_6302
//! doc: spec
//! section: 36.6
//! title: a slot declared with a Task-family return is admitted at the same instantiation
//! rule: … the sound spellings: a slot declared with a `Task`-family return (`f: () -> Task<T>`, pre-substitution mint-classified) or a concrete function type
//! cites: 36.6, 27.1.1
//! expect: run
//! stdout: 3
//! notes: r49-m77-10790 probes/corpus-candidates/11099_admit_sound_spelling.bzl.
//!   The slot is declared with a `Task`-family return, so the formation is
//!   mint-classified before the substitution and the instantiation is
//!   admitted; the first line is "3".

module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Q
  public static method Make<T>(f: () -> Task<T>): Task<T> => f();
end Q;
public class Program
  public static method Main(): int
    using var t := Q.Make<int>(lambda() => Task.FromResult(3));
    Console.WriteLine(t.Result);
    return 0;
  end Main;
end Program;
