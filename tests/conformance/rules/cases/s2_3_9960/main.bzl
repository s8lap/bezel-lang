//! case: s2_3_9960
//! doc: spec
//! section: 2.3
//! title: an imported user IFailure makes the bare IFailure arm ambiguous
//! rule: a same-named public exported by an explicitly imported module does not shadow it but makes the
//!   bare name **ambiguous** in that file
//! cites: 2.3, 2.2, 31.4
//! expect: reject
//! diagnostic: ambiguous
//! issue: 8414
//! notes: The twin is s31_4_9961, the same import with every arm qualified.
module App;

import Lib;

public class Program
  public static method Main()
    try
      Lib.R.Raise(4);
    catch
      IFailure => Console.WriteLine("F"),
      Exception => Console.WriteLine("E")
    end;
  end Main;
end Program;
