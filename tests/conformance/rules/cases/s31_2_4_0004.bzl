//! case: s31_2_4_0004
//! doc: spec
//! section: 31.2.4
//! title: a throw expression as a choice payload raises and is caught
//! rule: Has the bottom type and may appear anywhere an expression is expected.
//! cites: 35.3, 17.12
//! expect: run
//! stdout: caught
//! issue: 11229
//! notes: issue 11229
module Conf;
import System;
public choice Q
  A(X: int),
  N;
end Q;
public class Program
  public static method Main(): int
    var b := Q.N;
    try
      b := Q.A(throw new InvalidOperationException("x"));
    catch
      InvalidOperationException => Console.WriteLine("caught");
    end try;
    return 0;
  end Main;
end Program;
