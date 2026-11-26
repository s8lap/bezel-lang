//! case: s31_4_9962
//! doc: spec
//! section: 31.4
//! title: Exception.ToString of an IFailure-marked user class still renders its qualified name and Message
//! rule: A conforming rendering contains: the receiver's **qualified type name**
//! cites: 31.4, 8.5
//! expect: run
//! output: taken
//!   1 1
//! issue: 3302
//! notes: F2 (#3302) added the name slot to descriptors that F3 (#8414) gave an IFailure slot; the marked
//!   class keeps both behaviours.
module Conf;

public class Marked(message: string): Exception(message), IFailure
end Marked;

public class Program
  private static method Flag(b: bool): string => (if b then "1" else "0");

  public static method Main()
    try
      throw new Marked("mine");
    catch
      IFailure => Console.WriteLine("taken")
    end;
    try
      throw new Marked("mine");
    catch
      var e: Exception => Console.WriteLine($"{Program.Flag(e.ToString().Contains("Conf.Marked"))} {Program.Flag(e.ToString().Contains("mine"))}")
    end;
  end Main;
end Program;
