//! case: s28_14_9993
//! doc: spec
//! section: 28.14
//! title: a capture-free callback at the scoped parameter of an async method runs after the method resumes
//! rule: it may invoke it. It may not return it, move it into non-`scoped` storage, or store it
//!   in any other object.
//! cites: 30.1
//! expect: run
//! output: 7
//!   done
//! issue: 11002
module Conf;
import System;
import System.Threading.Tasks;
public class K
  public static async method RunS(scoped h: () -> ()): owned Task
    await Task.Delay(5);
    h();
  end RunS;
end K;
public class Program
  public static async method Main(): Task
    var t := K.RunS(lambda() => Console.WriteLine(7));
    await t;
    Console.WriteLine("done");
  end Main;
end Program;
