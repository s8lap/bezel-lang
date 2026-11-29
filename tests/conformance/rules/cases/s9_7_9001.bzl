//! case: s9_7_9001
//! doc: spec
//! section: 9.7
//! title: a record built from a by-value string parameter that its constructor rebinds
//!   keeps the literal
//! rule: Reference-typed fields in records are always borrows; the record does not own
//!   what they point to.
//! cites: 9.7, 28.9, 22.3
//! expect: run
//! stdout: 3
//! issue: 9821
module Conf;
// trace: Put(s) passes its parameter into the RD constructor, whose own parameter is rebound to "lit"
// trace: before S := s; the stored S is the 3-character literal

public record RD
  public readonly property S: string;
  public constructor(s: string)
    s := "lit";
    S := s;
  end constructor;
end RD;
public class Sink
  public property KeepD: RD := new RD("");
end Sink;
public class Program
  public static readonly K: Sink := new Sink();
  public static method Put(s: string)
    K.KeepD := new RD(s);
  end Put;
  public static method Main()
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepD.S.Length);
  end Main;
end Program;
