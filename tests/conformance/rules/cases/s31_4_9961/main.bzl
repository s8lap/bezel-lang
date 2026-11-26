//! case: s31_4_9961
//! doc: spec
//! section: 31.4
//! title: with a user IFailure imported, System.IFailure and Lib.IFailure arms select different classes
//! rule: a same-named public exported by an explicitly imported module does not shadow it but makes the
//!   bare name **ambiguous** in that file
//! cites: 2.3, 31.4, 7.5
//! expect: run
//! output: builtin
//!   user
//!   builtin
//!   other
//! issue: 8414
//! notes: IOException is IFailure-marked (stdlib 7.5) so the System.IFailure arm takes it; Mine lists only
//!   the user's IFailure; Sys lists System.IFailure by qualification; InvalidOperationException is
//!   neither.
module App;

import Lib;

public class Program
  public static method Main()
    for var kind in 1..4 do
      try
        Lib.R.Raise(kind);
      catch
        System.IFailure => Console.WriteLine("builtin"),
        Lib.IFailure => Console.WriteLine("user"),
        Exception => Console.WriteLine("other")
      end;
    end for;
  end Main;
end Program;
